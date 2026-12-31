#include <Glassier/Components/Gauge.h>

#include "Components/Primitives/PartLooks.h"
#include <Glassier/Components/HierarchicalColors.h>
#include <Glassier/Components/LevelIndicator.h>
#include <Glassier/Components/Primitives.h>
#include <Glassier/Components/ProgressIndicator.h>
#include <Glassier/Components/Text.h>
#include <Glassier/Components/ViewTree.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <utility>

namespace Glassier::Components {

namespace {

constexpr double Tau = 2.0 * std::numbers::pi;
// A ring's side, its texts and its line for that side.
constexpr double RingSide = 58.0, RingLine = 10.5, CentreFont = 24.0, CapacityFont = 30.0, BottomFont = 11.0;
constexpr double CentreWidth = 0.7, BottomWidth = 0.62, BottomHeight = 0.3, TrackOpacity = 0.35, CapacityLeast = 1e-4;
constexpr double LineTrack = 8.0, LineClear = 4.0, LineFont = 17.0;

//@own: how much of a pixel lies inside an outline that is `distance` points outside of its middle
double Covered(double distance, double scale) { return std::clamp(0.5 - distance * scale, 0.0, 1.0); }

//@own: the colour of a gradient's place, from 0 to 1
Color At(const std::vector<Color>& colors, double place) {
    if (colors.empty()) return {1.0f, 1.0f, 1.0f, 1.0f};
    const double along = std::clamp(place, 0.0, 1.0) * static_cast<double>(colors.size() - 1);
    const std::size_t i = std::min(static_cast<std::size_t>(along), colors.size() - 1), next = std::min(i + 1, colors.size() - 1);
    const float t = static_cast<float>(along - static_cast<double>(i));
    const auto mix = [t](float a, float b) { return a + (b - a) * t; };
    return {mix(colors[i].r, colors[next].r), mix(colors[i].g, colors[next].g), mix(colors[i].b, colors[next].b), mix(colors[i].a, colors[next].a)};
}

// A pixel of the picture, whatever is laid over it.
struct Ink {
    float r = 0.0f, g = 0.0f, b = 0.0f, a = 0.0f;
    //@own: source over
    void Over(const Color& color, double coverage) {
        const float alpha = color.a * static_cast<float>(coverage), rest = 1.0f - alpha;
        r = color.r * alpha + r * rest, g = color.g * alpha + g * rest, b = color.b * alpha + b * rest, a = alpha + a * rest;
    }
    //@own: destination out
    void Clear(double coverage) {
        const float rest = 1.0f - static_cast<float>(coverage);
        r *= rest, g *= rest, b *= rest, a *= rest;
    }
};

// How far a point is outside of a line of a width along a part of a circle with round ends, and where along it, 0 to 1. The angles are from
// `start` on, clockwise.
struct Arc {
    double radius, line, start, sweep;
    //@own: a point of the circle's middle line
    Point End(double part) const { return {radius * std::cos(start + sweep * part), radius * std::sin(start + sweep * part)}; }
    //@own: the angle from the start, the half turn away from the arc's middle its limit
    double Angle(Point p) const {
        double angle = std::fmod(std::atan2(p.y, p.x) - start, Tau);
        if (angle < 0.0) angle += Tau;
        return angle > sweep * 0.5 + std::numbers::pi ? angle - Tau : angle;
    }
    //@own: to the middle line, less half the width
    double Outside(Point p, double part) const {
        const double angle = Angle(p);
        if (angle >= 0.0 && angle <= sweep * part) return std::abs(std::hypot(p.x, p.y) - radius) - line * 0.5;
        const Point a = End(0.0), b = End(part);
        return std::min(std::hypot(p.x - a.x, p.y - a.y), std::hypot(p.x - b.x, p.y - b.y)) - line * 0.5;
    }
};

//@re D SwiftUI RingOverlay.body.getter
Ink RingAt(const GaugeInk& ink, Point p, double scale) {
    const double least = std::min(ink.width, ink.height), line = least / RingLine;
    const bool closed = ink.gap <= 0.0;
    const Arc arc{(least - line) * 0.5, line, std::numbers::pi * (closed ? 1.5 : 0.5) + ink.gap * 0.5, Tau - ink.gap};
    if (ink.mirrored) p.x = -p.x;
    // A closed ring's gradient runs from its last colour at the top to the first where it is full.
    const double place = arc.Angle(p) / arc.sweep;
    const Color color = At(ink.colors, closed ? 1.0 - (place < 0.0 ? 0.0 : place) : place);
    Ink out;
    if (ink.marker) {
        out.Over(color, Covered(arc.Outside(p, 1.0), scale));
        const Point dot = arc.End(ink.value);
        const double away = std::hypot(p.x - dot.x, p.y - dot.y);
        out.Clear(Covered(away - (line + 2.0 * least / 25.0) * 0.5, scale));
        out.Over(At(ink.colors, ink.value), Covered(away - line * 0.5, scale));
        return out;
    }
    const double track = closed ? std::abs(std::hypot(p.x, p.y) - arc.radius) - line * 0.5 : arc.Outside(p, 1.0);
    if (ink.value <= 0.0) return out.Over(color, Covered(track, scale) * TrackOpacity), out;
    const double filled = Covered(arc.Outside(p, std::max(ink.value, CapacityLeast)), scale);
    out.Over(color, Covered(track, scale) * TrackOpacity);
    out.Over(color, filled);
    return out;
}

//@re D SwiftUI AccessoryLinearGauge.body.getter
Ink LineAt(const GaugeInk& ink, Point p, double scale) {
    const double radius = LineTrack * 0.5, half = ink.width * 0.5 - radius;
    if (ink.mirrored) p.x = -p.x;
    Ink out;
    out.Over(At(ink.colors, (p.x + ink.width * 0.5) / ink.width), Covered(std::hypot(std::max(std::abs(p.x) - half, 0.0), p.y) - radius, scale));
    const double away = std::hypot(p.x - (ink.value * 2.0 - 1.0) * half, p.y);
    out.Clear(Covered(away - radius - LineClear, scale));
    out.Over(At(ink.colors, ink.value), Covered(away - radius, scale));
    return out;
}

// The picture of a gauge's ink, kept while it is the same.
struct Kept {
    GaugeInk ink;
    double scale = 0.0;
    std::shared_ptr<const Image> image;
};

struct InkView {
    GaugeInk ink;   // without the size and the value
    double value = 0.0;
    std::optional<double> height;   // none: as high as it is proposed
    Runtime::State<std::shared_ptr<Kept>> kept = std::make_shared<Kept>();

    //@own: the ink as one picture, its value moving with a change's animation
    Runtime::Element body() const {
        const Color tint = Runtime::Env<Runtime::TintKey>().value_or(HierarchicalColor(HierarchicalLevel::Primary, Runtime::Env<AppearanceKey>()));
        Runtime::LeafOptions leaf;
        leaf.kind = DrawnKind, leaf.values = {value}, leaf.mirrors = false;
        leaf.sizing = [height = height](const Runtime::ProposedSize& proposal) { return Size{proposal.width.value_or(10.0), height.value_or(proposal.height.value_or(10.0))}; };
        leaf.payload = std::make_shared<const DrawnLeaf>(DrawnLeaf{[ink = ink, tint, kept = *kept](const Runtime::DrawItem& item, Point origin, std::optional<double>, double scale, std::vector<ControlOverlay>& parts) {
            GaugeInk now = ink;
            now.width = item.frame.width, now.height = item.frame.height;
            now.value = std::clamp(item.values.empty() ? 0.0 : item.values.front(), 0.0, 1.0);
            if (now.width <= 0.0 || now.height <= 0.0) return false;
            if (!kept->image || kept->scale != scale || kept->ink != now) kept->ink = now, kept->scale = scale, kept->image = std::make_shared<const Image>(DrawGaugeInk(now, scale));
            const Image& image = *kept->image;
            ControlOverlay part;
            part.picture = kept->image, part.pictureKey = KeyOf(kept->image);
            part.frame = {origin.x + item.frame.x, origin.y + item.frame.y, image.width / scale, image.height / scale};
            if (now.colors.empty()) part.multiply = {tint.r, tint.g, tint.b, 1.0f}, part.opacity = tint.a;
            parts.push_back(std::move(part));
            return false;
        }});
        return Runtime::Leaf(std::move(leaf));
    }
};

//@own: a text of a gauge at a size, in the primary colour
Runtime::Element Label(const std::string& text, double size, bool semibold = false) {
    return semibold ? SemiboldText(text, size) : MediumText(text, size);
}

struct GaugeView {
    double value;
    GaugeOptions options;

    //@own: which of the texts there are, in their order around the middle
    static void Add(std::vector<Runtime::Element>& views, const std::string& text) {
        if (!text.empty()) views.push_back(Text(text));
    }
    //@own: the value's part of the range
    double Part() const {
        const double range = options.maximum - options.minimum;
        return range > 0.0 ? std::clamp((value - options.minimum) / range, 0.0, 1.0) : 0.0;
    }
    //@re D SwiftUI LinearCapacityGauge.body.getter
    Runtime::Element Bar() const {
        std::vector<Runtime::Element> row, column;
        Add(row, options.minimumValueLabel);
        row.push_back(LevelIndicator(Part(), {.maximum = 1.0, .color = Runtime::Env<Runtime::TintKey>()}));
        Add(row, options.maximumValueLabel);
        Add(column, options.label);
        column.push_back(Runtime::HStack({}, std::move(row)));
        Add(column, options.currentValueLabel);
        return Runtime::VStack({}, std::move(column));
    }
    //@re D SwiftUI sub_19B5DA5C8
    Runtime::Element ThinBar() const {
        std::vector<Runtime::Element> row, column;
        Add(column, options.label);
        column.push_back(ProgressBar(Part()));
        Add(column, options.currentValueLabel);
        Add(row, options.minimumValueLabel);
        row.push_back(Runtime::VStack({.alignment = Runtime::HorizontalAlignment::Leading}, std::move(column)));
        Add(row, options.maximumValueLabel);
        return Runtime::HStack({}, std::move(row));
    }
    //@re D SwiftUI AccessoryLinearGauge.body.getter
    Runtime::Element Line() const {
        std::vector<Runtime::Element> row;
        const std::string& leading = options.minimumValueLabel.empty() ? options.currentValueLabel : options.minimumValueLabel;
        if (!leading.empty()) row.push_back(Label(leading, LineFont, true));
        // The picture is as high as what is cleared around the dot; the line is the height of the track.
        row.push_back(Runtime::Element(InkView{{.marker = true, .mirrored = Mirrored(), .colors = options.gradient}, Part(), LineTrack + 2.0 * LineClear}).Padding(Runtime::EdgeSet::Vertical, -LineClear));
        if (!options.maximumValueLabel.empty()) row.push_back(Label(options.maximumValueLabel, LineFont, true));
        return Runtime::HStack({}, std::move(row));
    }
    //@own: whether the environment is read from right to left
    static bool Mirrored() { return Runtime::Env<Runtime::LayoutDirectionKey>() == Runtime::LayoutDirection::RightToLeft; }
    // What is in the gap: the range's ends where there is a minimum, else the label, down to 0.8 of its size where it does not fit.
    //@re D SwiftUI SizedHalfOpenCircularGauge.bottomContent(proxy:)
    Runtime::Element Bottom() const {
        Runtime::Element content = options.minimumValueLabel.empty()
                                       ? Label(options.label, BottomFont)
                                       : Runtime::HStack({}, {Label(options.minimumValueLabel, BottomFont), Runtime::Spacer(1.5), Label(options.maximumValueLabel, BottomFont)});
        // A baseline offset of 2.5 makes the line that much higher, so in the middle of its frame it is half of it up; the middle's 2 likewise.
        return std::move(content).MinimumScaleFactor(0.8).Frame(RingSide * BottomWidth, RingSide * BottomHeight).Offset(0.0, -1.25);
    }
    //@re D SwiftUI SizedHalfOpenCircularGauge.body.getter
    Runtime::Element Open() const {
        // The gap is wider under two numbers, which stand below the ring's ends; one text stands between them.
        const bool ends = !options.minimumValueLabel.empty() && !options.maximumValueLabel.empty();
        std::vector<Runtime::Element> layers{InkView{{.ring = true, .gap = ends ? Tau / 3.0 : std::numbers::pi * 0.5, .marker = true, .mirrored = Mirrored(), .colors = options.gradient}, Part(), std::nullopt}};
        if (!options.currentValueLabel.empty()) layers.push_back(Label(options.currentValueLabel, CentreFont).MinimumScaleFactor(0.01).Frame(RingSide * CentreWidth, std::nullopt).Offset(0.0, -1.0));
        if (!options.minimumValueLabel.empty() || !options.label.empty()) layers.push_back(Runtime::VStack({.spacing = 0.0}, {Runtime::Spacer(0.0), Bottom()}));
        return Runtime::ZStack({}, std::move(layers)).Frame(RingSide, RingSide);
    }
    //@re D SwiftUI sub_19AEA6578
    Runtime::Element Closed() const {
        std::vector<Runtime::Element> layers{InkView{{.ring = true, .mirrored = Mirrored(), .colors = options.gradient}, Part(), std::nullopt}};
        const std::string& middle = options.currentValueLabel.empty() ? options.label : options.currentValueLabel;
        if (!middle.empty()) layers.push_back(Label(middle, CapacityFont).Frame(RingSide * CentreWidth, RingSide * 0.5));
        return Runtime::ZStack({}, std::move(layers)).Frame(RingSide, RingSide);
    }
    //@own: the style's view, told of as its label and its value
    Runtime::Element body() const {
        Runtime::Element gauge = options.style == GaugeStyle::LinearCapacity            ? Bar()
                                 : options.style == GaugeStyle::AccessoryLinearCapacity ? ThinBar()
                                 : options.style == GaugeStyle::AccessoryLinear         ? Line()
                                 : options.style == GaugeStyle::AccessoryCircular       ? Open()
                                                                                       : Closed();
        const std::string said = options.currentValueLabel.empty() ? std::to_string(static_cast<int>(std::lround(Part() * 100.0))) + "%" : options.currentValueLabel;
        return std::move(gauge).Accessibility({.label = options.label, .value = said, .role = Runtime::AccessibilityRole::Progress, .children = Runtime::AccessibilityChildren::Ignore});
    }
};

} // namespace

//@own: each pixel by how far it is from the outlines
Image DrawGaugeInk(const GaugeInk& ink, double scale) {
    const int width = std::max(static_cast<int>(std::lround(ink.width * scale)), 1), height = std::max(static_cast<int>(std::lround(ink.height * scale)), 1);
    Image image = Image::Make(width, height);
    float* out = image.rgba.data();
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x, out += 4) {
            const Point p{(x + 0.5) / scale - ink.width * 0.5, (y + 0.5) / scale - ink.height * 0.5};
            const Ink at = ink.ring ? RingAt(ink, p, scale) : LineAt(ink, p, scale);
            out[0] = at.r, out[1] = at.g, out[2] = at.b, out[3] = at.a;
        }
    return image;
}

//@own: see the header
Runtime::Element Gauge(double value, GaugeOptions options) { return GaugeView{value, std::move(options)}; }

} // namespace Glassier::Components
