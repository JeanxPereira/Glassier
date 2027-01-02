#include <Glassier/Components/LevelIndicator.h>

#include <Glassier/Asset/Catalog.h>
#include <Glassier/Components/ControlArt.h>
#include <Glassier/Components/HierarchicalColors.h>
#include <Glassier/Components/Primitives.h>
#include <Glassier/Components/ViewTree.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <utility>

namespace Glassier::Components {

namespace {

// The bar in the 18 points of its picture, the last two of them empty, and what its mask rounds off (renditions 221, 222 and 223 of Aqua and
// DarkAqua, element 167).
constexpr double BarHeight = 16.0, PictureHeight = 18.0, BarRadius = 2.25, OutlineWidth = 0.5;
constexpr Color TrackLight{0.0f, 0.0f, 0.0f, 18.0f / 255.0f}, TrackDark{1.0f, 1.0f, 1.0f, 26.0f / 255.0f}, Outline{0.0f, 0.0f, 0.0f, 33.0f / 255.0f};
// The marks (renditions 225 and 226), one point wide in seven: what is painted of them.
constexpr double TickHeight = 7.0, TickWidth = 1.0;
constexpr double StarSide = 12.0;
constexpr double PlaceholderFade = 0.25;

//@own: the range's end
double MaximumOf(const LevelIndicatorOptions& o) { return o.maximum.value_or(o.style == LevelIndicatorStyle::Continuous ? 100.0 : 5.0); }
//@own: how many units the range has
int UnitsOf(const LevelIndicatorOptions& o) { return std::max(static_cast<int>(std::floor(MaximumOf(o) - o.minimum + 0.5)), 0); }
//@own: a value's part of the range
double FractionOf(double value, const LevelIndicatorOptions& o) {
    const double range = MaximumOf(o) - o.minimum;
    return range > 0.0 ? std::clamp((value - o.minimum) / range, 0.0, 1.0) : 0.0;
}

// A place nearer than an eighth to a whole one is that one; the others go down.
//@re D AppKit _NSLevelIndicatorRectOfDiscreteSegment
double Snapped(double x) {
    const double whole = std::round(x);
    return std::abs(x - whole) <= 0.125 ? whole : std::floor(x);
}

//@own: a fill of the bar's shape
ControlOverlay Fill(const Rect& frame, const Color& color) {
    ControlOverlay part;
    part.frame = frame, part.cornerRadius = std::min(BarRadius, frame.width * 0.5), part.color = color;
    return part;
}

struct Drawing {
    double value = 0.0;
    LevelIndicatorOptions options;
    Appearance appearance = Appearance::Light;
    std::shared_ptr<const LevelIndicatorArt> art;

    //@re D AppKit sub_18B1071A4
    Color ColorAt(Level level) const {
        if (options.color && level == Level::Normal) return *options.color;
        return art ? art->levels[appearance == Appearance::Dark ? 1 : 0][static_cast<std::size_t>(level)] : Color{};
    }
    //@re D AppKit -[_NSLevelIndicatorContinuousCapacityCore layoutIndicatorWithState:inRect:]
    void Continuous(const Rect& bar, std::vector<ControlOverlay>& parts) const {
        parts.push_back(Fill(bar, appearance == Appearance::Dark ? TrackDark : TrackLight));
        for (const LevelZone& zone : LevelZones(value, options, bar.width))
            if (zone.to > zone.from) parts.push_back(Fill({bar.x + zone.from, bar.y, zone.to - zone.from, bar.height}, ColorAt(zone.level)));
        ControlOverlay outline = Fill(bar, Outline);
        outline.ring = OutlineWidth;
        parts.push_back(std::move(outline));
    }
    // Each segment is a bar of its own; they touch.
    //@re D AppKit -[_NSLevelIndicatorDiscreteCapacityCore layoutIndicatorWithState:inRect:]
    void Discrete(const Rect& bar, std::vector<ControlOverlay>& parts) const {
        const int count = UnitsOf(options);
        for (int i = 0; i < count; ++i) {
            const double from = Snapped(bar.x + bar.width * i / count), to = i + 1 == count ? bar.x + bar.width : Snapped(bar.x + bar.width * (i + 1) / count);
            const Rect segment{from, bar.y, to - from, bar.height};
            const double own = options.minimum + i + 1;
            parts.push_back(Fill(segment, appearance == Appearance::Dark ? TrackDark : TrackLight));
            if (own <= value) parts.push_back(Fill(segment, ColorAt(LevelOf(options.tiered ? own : value, options.warning, options.critical))));
            ControlOverlay outline = Fill(segment, Outline);
            outline.ring = OutlineWidth;
            parts.push_back(std::move(outline));
        }
    }
    //@re D AppKit sub_18B10EC14
    void Rating(const Rect& row, double scale, std::vector<ControlOverlay>& parts) const {
        const auto& star = art ? art->star[scale > 1.0 ? 1 : 0] : nullptr;
        if (!star) return;
        const int count = UnitsOf(options), filled = static_cast<int>(std::floor((MaximumOf(options) - options.minimum) * FractionOf(value, options) + 0.5));
        const Color lit = options.color.value_or(HierarchicalColor(HierarchicalLevel::Secondary, appearance));
        Color rest = HierarchicalColor(HierarchicalLevel::Quaternary, appearance);
        if (options.color) rest = lit, rest.a *= static_cast<float>(PlaceholderFade);
        for (int i = 0; i < count; ++i) {
            ControlOverlay part;
            part.frame = {row.x + StarSide * i, row.y + std::round((row.height - StarSide) * 0.5), StarSide, StarSide};
            part.picture = star, part.pictureKey = scale > 1.0 ? "NSLevelIndicatorStar@2x" : "NSLevelIndicatorStar";
            const Color& color = i < filled ? lit : rest;
            part.multiply = {color.r, color.g, color.b, 1.0f}, part.opacity = color.a;
            parts.push_back(std::move(part));
        }
    }
    //@re D AppKit sub_18B1059D8
    void Ticks(const Rect& frame, std::vector<ControlOverlay>& parts) const {
        const bool dark = appearance == Appearance::Dark;
        const double top = frame.y + PictureHeight;
        for (int i = 0; i < options.ticks; ++i) {
            const bool major = LevelTickIsMajor(i, options.ticks, options.majorTicks);
            const double centre = options.ticks == 1 ? frame.width * 0.5 : frame.width * i / (options.ticks - 1);
            ControlOverlay part;
            part.frame = {frame.x + std::clamp(Snapped(centre - TickWidth * 0.5), 0.0, std::max(frame.width - TickWidth, 0.0)), top + (major ? 1.0 : 2.0), TickWidth, major ? 6.0 : 3.0};
            part.color = dark ? Color{1.0f, 1.0f, 1.0f, 64.0f / 255.0f} : Color{0.0f, 0.0f, 0.0f, (major ? 64.0f : 49.0f) / 255.0f};
            parts.push_back(std::move(part));
        }
    }
};

// A press and a drag set the value where the pointer is, the keys a unit or a tenth of the range more or less.
class LevelInput final : public Runtime::InputHandler {
public:
    //@own: UIKit has it as a UIControl that is dragged
    bool KeepsTouch() const override { return true; }
    //@own: what changes a level, at the value it was described with
    LevelInput(double value, LevelIndicatorOptions options, std::function<void(double)> action) : value_(value), options_(std::move(options)), action_(std::move(action)) {}

    //@re D AppKit sub_18B10AB98
    void OnPointer(Runtime::PointerPhase phase, Point point, Size size, int, Runtime::KeyModifiers) override {
        if (phase == Runtime::PointerPhase::Down || phase == Runtime::PointerPhase::Drag) Take(LevelAt(point.x, size.width, options_));
    }
    //@re D AppKit sub_18B10AE78
    bool OnKey(Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers) override {
        if (phase == Runtime::KeyPhase::Up) return false;
        const double range = MaximumOf(options_) - options_.minimum, page = range > 10.0 ? std::floor(range / 10.0 + 0.5) : 1.0;
        switch (key) {
        case Runtime::Key::Left:
        case Runtime::Key::Down: return Take(value_ - 1.0), true;
        case Runtime::Key::Right:
        case Runtime::Key::Up: return Take(value_ + 1.0), true;
        case Runtime::Key::PageUp: return Take(value_ + page), true;
        case Runtime::Key::PageDown: return Take(value_ - page), true;
        case Runtime::Key::Home: return Take(options_.minimum), true;
        case Runtime::Key::End: return Take(MaximumOf(options_)), true;
        default: return false;
        }
    }
    //@re D AppKit sub_18B10A980
    bool Focusable() const override { return true; }
    //@re D AppKit sub_18B10C708
    FocusShape Focus(Size size) const override {
        return {{0.0, 0.0, size.width, options_.style == LevelIndicatorStyle::Rating ? size.height : BarHeight}, options_.style == LevelIndicatorStyle::Rating ? 0.0 : BarRadius};
    }
    //@own: the caller told of another value in the range
    void Take(double value) {
        value = std::clamp(value, options_.minimum, std::max(MaximumOf(options_), options_.minimum));
        if (value != value_ && action_) action_(value);
    }
    double Value() const { return value_; }
    const LevelIndicatorOptions& Options() const { return options_; }

private:
    double value_;
    LevelIndicatorOptions options_;
    std::function<void(double)> action_;
};

//@own: a level that is changed, as a slider of its own steps
void DescribeEdited(const Runtime::DrawItem& item, Runtime::AccessibilityNode& node) {
    const auto input = std::static_pointer_cast<LevelInput>(item.input);
    node.role = Runtime::AccessibilityRole::Slider;
    node.range = {input->Value(), input->Options().minimum, MaximumOf(input->Options()), 1.0};
    node.adjust = Runtime::AccessibilityArrows(item);
    node.setValue = [input](double value) { input->Take(value); };
}

} // namespace

//@re D AppKit sub_18B10C22C
Level LevelOf(double value, double warning, double critical) {
    if (warning == critical) return Level::Normal;
    if (warning < critical) return value >= critical ? Level::Critical : value >= warning ? Level::Warning : Level::Normal;
    return value <= critical ? Level::Critical : value <= warning ? Level::Warning : Level::Normal;
}

//@re D AppKit sub_18B10CA58
std::vector<LevelZone> LevelZones(double value, const LevelIndicatorOptions& o, double width) {
    const auto at = [&](double v) { return std::round(width * FractionOf(v, o)); };
    if (!o.tiered || o.warning == o.critical) return {{0.0, at(value), LevelOf(value, o.warning, o.critical)}};
    const bool rises = o.warning < o.critical;
    const double first = std::min(value, rises ? o.warning : o.critical), second = std::min(value, rises ? o.critical : o.warning);
    std::vector<LevelZone> zones{{0.0, at(first), rises ? Level::Normal : Level::Critical}, {at(first), at(second), Level::Warning}, {at(second), at(value), rises ? Level::Critical : Level::Normal}};
    std::erase_if(zones, [](const LevelZone& zone) { return zone.to <= zone.from; });
    return zones;
}

//@re D AppKit sub_18B10AB98
double LevelAt(double x, double width, const LevelIndicatorOptions& o) {
    const double maximum = MaximumOf(o);
    double value = o.minimum + (width > 0.0 ? x / width : 0.0) * (maximum - o.minimum);
    if (o.style != LevelIndicatorStyle::Continuous) value = std::ceil(value);
    return std::clamp(value, o.minimum, std::max(maximum, o.minimum));
}

//@re D AppKit sub_18B105864
bool LevelTickIsMajor(int tick, int ticks, int majorTicks) {
    const int majors = std::min(majorTicks, ticks);
    if (majors <= 0) return false;
    if (ticks == 1) return majorTicks == 1;
    return (majors - 1) * tick % (ticks - 1) == 0 && (majors > 1 || tick == 0);
}

//@own: the colours of the two catalogs, and the star as white
std::shared_ptr<const LevelIndicatorArt> LoadLevelIndicatorArt(const Asset::Catalog& aqua, const Asset::Catalog& darkAqua, const Asset::Catalog& appearance, std::string* error) {
    auto art = std::make_shared<LevelIndicatorArt>();
    const char* const names[3] = {"systemGreenColor", "systemYellowColor", "systemRedColor"};
    for (std::size_t i = 0; i < 3; ++i) art->levels[0][i] = aqua.SystemColor(names[i]).value_or(Color{}), art->levels[1][i] = darkAqua.SystemColor(names[i]).value_or(Color{});
    for (std::uint16_t scale = 1; scale <= 2; ++scale) {
        Image star = Asset::FacetImage(appearance, "LevelIndicatorStar", 0, scale, error);
        if (star.width == 0) return nullptr;
        for (std::size_t i = 0; i + 3 < star.rgba.size(); i += 4) star.rgba[i] = star.rgba[i + 1] = star.rgba[i + 2] = star.rgba[i + 3];
        art->star[scale - 1u] = std::make_shared<const Image>(std::move(star));
    }
    return art;
}

// A bar and segments are as wide as they are proposed, stars twelve points each.
//@re D AppKit sub_18B106C64
Runtime::Element LevelIndicatorView::body() const {
    auto drawing = std::make_shared<Drawing>();
    drawing->value = value, drawing->options = options, drawing->appearance = Runtime::Env<AppearanceKey>();
    if (const auto shared = Runtime::Env<ControlArtKey>()) drawing->art = shared->Levels();
    const bool rating = options.style == LevelIndicatorStyle::Rating, ticks = options.ticks > 0 && !rating;
    const double stars = StarSide * UnitsOf(options);
    Runtime::LeafOptions leaf;
    leaf.kind = DrawnKind;
    leaf.sizing = [rating, ticks, stars](const Runtime::ProposedSize& proposal) {
        return rating ? Size{stars, StarSide} : Size{proposal.width.value_or(0.0), ticks ? PictureHeight + TickHeight : BarHeight};
    };
    leaf.payload = std::make_shared<const DrawnLeaf>(DrawnLeaf{[drawing](const Runtime::DrawItem& item, Point origin, std::optional<double>, double scale, std::vector<ControlOverlay>& parts) {
        const Rect frame{origin.x + item.frame.x, origin.y + item.frame.y, item.frame.width, item.frame.height};
        const Rect bar{frame.x, frame.y, frame.width, BarHeight};
        switch (drawing->options.style) {
        case LevelIndicatorStyle::Continuous: drawing->Continuous(bar, parts); break;
        case LevelIndicatorStyle::Discrete: drawing->Discrete(bar, parts); break;
        case LevelIndicatorStyle::Rating: return drawing->Rating(frame, scale, parts), false;
        }
        drawing->Ticks(frame, parts);
        return false;
    }});
    if (action && Runtime::Env<IsEnabledKey>()) leaf.input = std::make_shared<LevelInput>(value, options, action), leaf.describe = DescribeEdited;
    Runtime::Element element = Runtime::Leaf(std::move(leaf));
    if (action) return element;
    return std::move(element).AccessibilityValue(std::format("{:g}", value));
}

//@own: a level that is only shown
Runtime::Element LevelIndicator(double value, LevelIndicatorOptions options) { return LevelIndicatorView{value, std::move(options)}; }
//@own: a level that is changed: the binding's value and its write
Runtime::Element LevelIndicator(Runtime::Binding<double> value, LevelIndicatorOptions options) { return LevelIndicatorView{*value, std::move(options), value.Setter()}; }

} // namespace Glassier::Components
