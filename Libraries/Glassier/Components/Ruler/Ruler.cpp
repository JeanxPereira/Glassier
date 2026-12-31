#include <Glassier/Components/Ruler.h>

#include <Glassier/Components/Button.h>
#include <Glassier/Components/Canvas.h>
#include <Glassier/Components/HierarchicalColors.h>
#include <Glassier/Components/LabelMeasure.h>
#include <Glassier/Components/Path.h>
#include <Glassier/Components/Primitives.h>
#include <Glassier/Components/Text.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <memory>
#include <optional>
#include <utility>

namespace Glassier::Components {

namespace {

constexpr double kLeastSpacing = 5.0, kLeastLabelSpacing = 50.0;
constexpr double kLongest = RulerThickness - 6.0;
constexpr double kLabelSize = 9.0;
constexpr double kMarkerSize = 11.0;
constexpr double kCellInset = 2.0;   // NSTextFieldCell's, on either side of its text

struct Steps {
    double points;
    std::vector<double> up, down;
};
//@re D AppKit +[NSRulerView initialize]
Steps StepsOf(RulerUnit unit) {
    switch (unit) {
    case RulerUnit::Centimeters: return {28.35, {2.0}, {0.5, 0.2}};
    case RulerUnit::Points: return {1.0, {10.0}, {0.5}};
    case RulerUnit::Picas: return {12.0, {10.0}, {0.5}};
    default: return {72.0, {2.0}, {0.5}};
    }
}

// A tick along the ruler: where, how long, and its number when it has one.
struct Tick {
    double at = 0.0, length = 0.0;
    std::optional<long long> number;
};
//@re D AppKit -[NSRulerView drawHashMarksAndLabelsInRect:]
std::vector<Tick> TicksOf(const RulerHashes& hashes, double origin, double length) {
    std::vector<Tick> ticks;
    auto index = static_cast<long long>(std::floor(-origin / hashes.spacing - hashes.interval));
    index = static_cast<long long>(hashes.conversion * std::floor(hashes.spacing * static_cast<double>(index) / hashes.conversion) / hashes.spacing);
    const auto last = static_cast<long long>(std::floor((length - origin) / hashes.spacing + hashes.interval));
    for (; index <= last; ++index) {
        Tick tick;
        tick.at = std::round(origin + hashes.spacing * static_cast<double>(index));
        if (index % hashes.interval == 0) tick.length = kLongest, tick.number = std::llrint(hashes.spacing * static_cast<double>(index) / hashes.conversion);
        else tick.length = kLongest * hashes.lengths[static_cast<std::size_t>(std::llabs(index)) % hashes.lengths.size()];
        ticks.push_back(tick);
    }
    return ticks;
}

struct RulerView {
    RulerOptions options;
    // The marker that is dragged, and whether it is away from the ruler.
    Runtime::State<int> dragged = -1;
    Runtime::State<bool> away = false;
    Runtime::State<double> began = 0.0;   // where it was

    //@own: the rule, the numbers up a vertical one, and the markers
    Runtime::Element body() {
        const RulerHashes hashes = RulerHashesOf(options.unit, options.zoom);
        const bool vertical = options.vertical;
        const double top = vertical ? 0.0 : RulerMarkerThickness, origin = options.origin;
        auto rule = Canvas([hashes, vertical, top, origin](GraphicsContext& context, Size size) {
            const Appearance appearance = context.ColorScheme();
            const Color ticks = HierarchicalColor(HierarchicalLevel::Tertiary, appearance), label = HierarchicalColor(HierarchicalLevel::Primary, appearance);
            const double length = vertical ? size.height : size.width;
            context.Clip({0.0, 0.0, size.width, size.height});
            context.Fill(Path::Rectangle(vertical ? Rect{0.0, 0.0, 1.0, length} : Rect{0.0, top, length, 1.0}), HierarchicalColor(HierarchicalLevel::Tertiary, appearance));
            for (const Tick& tick : TicksOf(hashes, origin, length)) {
                context.Fill(Path::Rectangle(vertical ? Rect{1.0, tick.at, tick.length - 1.0, 1.0} : Rect{tick.at, top + 1.0, 1.0, tick.length - 1.0}), ticks);
                if (vertical || !tick.number) continue;
                const CanvasText style{.pointSize = kLabelSize, .color = label, .anchor = Runtime::UnitPoint{0.0, 0.0}};
                const std::string number = std::to_string(*tick.number);
                context.Draw(number, {tick.at + 1.0 + kCellInset, top + kLongest - context.Measure(number, style).height + 4.0}, style);
            }
        });
        std::vector<Runtime::Element> layers{std::move(rule).Id("Rule")};
        if (vertical)
            layers.push_back(Runtime::GeometryReader([hashes, origin](const Runtime::GeometryProxy& proxy) {
                const std::shared_ptr<const LabelMeasure> measure = Runtime::Env<LabelMeasureKey>();
                const double scale = Runtime::Env<DisplayScaleKey>();
                std::vector<Runtime::Element> numbers;
                std::vector<std::string> seams;
                for (const Tick& tick : TicksOf(hashes, origin, proxy.GetSize().height)) {
                    if (!tick.number || !measure) continue;
                    // Written upwards, its end at the tick.
                    const std::string number = std::to_string(*tick.number);
                    const Size size = measure->Measure(number, kLabelSize, scale, seams);
                    numbers.push_back(Text(number, kLabelSize).FixedSize(true, true).RotationEffect(-90.0)
                                          .Offset(kLongest - 6.0 + (size.height - size.width) * 0.5, tick.at + kCellInset + (size.width - size.height) * 0.5).Id(number));
                }
                return Runtime::ZStack(Runtime::Alignment::TopLeading(), std::move(numbers)).Frame(proxy.GetSize().width, proxy.GetSize().height, Runtime::Alignment::TopLeading()).Clipped();
            }).Id("Numbers"));
        for (std::size_t i = 0; i < options.markers.size(); ++i) layers.push_back(Marker(static_cast<int>(i)));
        return Runtime::ZStack(Runtime::Alignment::TopLeading(), std::move(layers))
            .Frame(vertical ? std::optional<double>(RulerThickness) : std::nullopt, vertical ? std::nullopt : std::optional<double>(RulerThickness + RulerMarkerThickness));
    }

    //@own: a marker over its place, and its drag
    Runtime::Element Marker(int index) {
        const RulerMarker& marker = options.markers[static_cast<std::size_t>(index)];
        const bool vertical = options.vertical, hidden = *dragged == index && *away && marker.removed;
        const double at = options.origin + marker.at * options.zoom;
        Runtime::Element shown = SymbolImage(marker.symbol, kMarkerSize).Frame(RulerMarkerThickness, RulerMarkerThickness, vertical ? Runtime::Alignment{} : Runtime::Alignment{.vertical = Runtime::VerticalAlignment::Bottom})
                                     .Accessibility({.label = marker.label, .role = Runtime::AccessibilityRole::Image});
        if (marker.moved || marker.removed)
            shown = std::move(shown).ContentShape().Gesture(
                Runtime::DragGesture(0.0)
                    .OnChanged([dragged = dragged, away = away, began = began, index, vertical, start = marker.at, zoom = options.zoom, moved = marker.moved](const Runtime::DragValue& drag) {
                        const Point by = drag.Translation();
                        if (*dragged != index) began.Set(start);
                        dragged.Set(index), away.Set(std::abs(vertical ? by.x : by.y) > RulerThickness + RulerMarkerThickness);
                        if (moved) moved(*began + (vertical ? by.y : by.x) / zoom);
                    })
                    .OnEnded([dragged = dragged, away = away, removed = marker.removed](const Runtime::DragValue&) {
                        const bool out = *away;
                        dragged.Set(-1), away.Set(false);
                        if (out && removed) removed();
                    }));
        const double half = RulerMarkerThickness * 0.5;
        return std::move(shown).Opacity(hidden ? 0.0 : 1.0).Offset(vertical ? 1.0 : at - half, vertical ? at - half : 0.0).Id("Marker" + std::to_string(index));
    }
};

} // namespace

//@re D AppKit +[NSRulerView initialize]
double RulerUnitPoints(RulerUnit unit) { return StepsOf(unit).points; }

//@re D AppKit -[NSRulerView _hashMarkDictionaryForDocView:measurementUnitToBoundsConversionFactor:stepUpCycle:stepDownCycle:minimumHashSpacing:minimumLabelSpacing:]
RulerHashes RulerHashesOf(RulerUnit unit, double zoom) {
    const Steps steps = StepsOf(unit);
    RulerHashes out;
    out.conversion = out.spacing = steps.points * (zoom > 0.0 ? zoom : 1.0);
    std::size_t halvings = 0;
    if (out.conversion >= kLeastSpacing) {
        for (double next = out.spacing * steps.down[0]; next > kLeastSpacing; next = out.spacing * steps.down[halvings % steps.down.size()]) out.spacing = next, ++halvings;
    } else {
        for (std::size_t i = 0; out.spacing < kLeastSpacing; ++i) out.spacing *= steps.up[i % steps.up.size()];
    }
    double labels = out.conversion;
    for (std::size_t i = 0; labels < kLeastLabelSpacing; ++i) labels *= steps.up[i % steps.up.size()];
    out.interval = std::max(static_cast<int>(std::round(labels / out.spacing)), 1);
    out.lengths = {0.5};
    double length = 0.5;
    for (std::size_t i = 0; i < halvings; ++i) {
        length -= 0.25 / static_cast<double>(halvings);
        const int more = static_cast<int>(std::rint(1.0 / steps.down[i % steps.down.size()]) - 1.0);
        for (std::size_t at = out.lengths.size(); at >= 1; --at) out.lengths.insert(out.lengths.begin() + static_cast<std::ptrdiff_t>(at), static_cast<std::size_t>(more), length);
    }
    return out;
}

//@own: see the header
Runtime::Element Ruler(RulerOptions options) { return RulerView{std::move(options)}; }

} // namespace Glassier::Components
