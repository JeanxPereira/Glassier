#include <Glassier/Components/Primitives.h>

#include <Glassier/Components/Button.h>
#include <Glassier/Components/Paragraph.h>
#include <Glassier/Components/Text.h>

#include "PartLooks.h"
#include "TextBlockDrawing.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <utility>

namespace Glassier::Components {

namespace {

//@own: a text or a symbol; a shape and a picture only decorate
void DescribePart(const Runtime::DrawItem& item, Runtime::AccessibilityNode& node) {
    const ControlOverlay& look = static_cast<const PartDrawing*>(item.payload.get())->look;
    if (!look.text.empty()) node.role = Runtime::AccessibilityRole::StaticText, node.label = look.text;
    else if (!look.symbol.empty()) node.role = Runtime::AccessibilityRole::Image, node.label = SymbolWords(look.symbol);
}

//@own: the leaf of a look, sized by `sizing`
Runtime::Element PartLeaf(PartDrawing drawing, std::function<Size(const Runtime::ProposedSize&)> sizing) {
    Runtime::LeafOptions leaf;
    leaf.kind = PartKind;
    leaf.sizing = std::move(sizing);
    leaf.values = AnimatableColor(drawing.look.color);
    leaf.payload = std::make_shared<const PartDrawing>(std::move(drawing));
    leaf.describe = DescribePart;
    return Runtime::Leaf(std::move(leaf));
}

//@re D SwiftUICore Shape.sizeThatFits(_:)
Size ShapeSize(const Runtime::ProposedSize& proposal) { return {proposal.width.value_or(10.0), proposal.height.value_or(10.0)}; }

//@re D SwiftUICore Circle.sizeThatFits(_:)
Size CircleSize(const Runtime::ProposedSize& proposal) {
    const Size size = ShapeSize(proposal);
    const double side = std::min(size.width, size.height);
    return {side, side};
}

struct SymbolImageView {
    ControlOverlay look;
    double replace = 0.0;
    //@own: the symbol measured by the environment's measure at its size and weight
    Runtime::Element body() const {
        const std::shared_ptr<const LabelMeasure> measure = Runtime::Env<LabelMeasureKey>();
        const std::optional<Size> size = measure ? measure->MeasureSymbolAt(look.symbol, look.pointSize, Runtime::Env<DisplayScaleKey>(), look.weight) : std::nullopt;
        PartDrawing drawing{look};
        drawing.replace = Runtime::Env<ContentTransitionKey>() == ContentTransition::SymbolReplace ? SymbolReplaceLongest : replace;
        return PartLeaf(std::move(drawing), [size](const Runtime::ProposedSize& proposal) { return size ? *size : ShapeSize(proposal); });
    }
};

//@own: the whole text, however its lines are broken
void DescribeTextBlock(const Runtime::DrawItem& item, Runtime::AccessibilityNode& node) {
    const std::string& text = static_cast<const TextBlockDrawing*>(item.payload.get())->look.text;
    if (!text.empty()) node.role = Runtime::AccessibilityRole::StaticText, node.label = text;
}

struct TextBlockView {
    ControlOverlay look;
    TextBlockStyle style;
    std::optional<TextCaret> caret;
    std::optional<HierarchicalLevel> level;
    //@own: the lines broken for the proposal by the environment's measure
    Runtime::Element body() const {
        auto drawing = std::make_shared<TextBlockDrawing>();
        drawing->look = look, drawing->style = style, drawing->caret = caret;
        if (level) drawing->look.color = LevelColor(*level);
        drawing->measure = Runtime::Env<LabelMeasureKey>(), drawing->scale = Runtime::Env<DisplayScaleKey>();
        if (!caret) drawing->least = Runtime::Env<MinimumScaleFactorKey>();
        Runtime::LeafOptions leaf;
        leaf.kind = TextBlockKind;
        if (drawing->measure)
            // The first line's guides; SwiftUI's own values are not read (as the Text's, Text.cpp).
            leaf.explicitAlignment = [drawing](Runtime::AlignmentKey key, Size size) -> std::optional<double> {
                const TextBlockDrawing::Laid& laid = drawing->Of(size);
                if (key == Runtime::AlignmentKey::Vertical(Runtime::VerticalAlignment::FirstTextLineCenter)) return laid.lineHeight * 0.5;
                const bool last = key == Runtime::AlignmentKey::Vertical(Runtime::VerticalAlignment::LastTextBaseline);
                if (!last && key != Runtime::AlignmentKey::Vertical(Runtime::VerticalAlignment::FirstTextBaseline)) return std::nullopt;
                std::optional<double> ascent = drawing->measure->Ascent(laid.pointSize, drawing->look.semibold);
                if (ascent) *ascent += (laid.lineHeight - laid.textHeight) * 0.5 + (last ? size.height - laid.lineHeight : 0.0);
                return ascent;
            };
        leaf.sizing = [drawing](const Runtime::ProposedSize& proposal) {
            constexpr double kAny = std::numeric_limits<double>::infinity();
            return drawing->In(std::max(proposal.width.value_or(kAny), 0.0), std::max(proposal.height.value_or(kAny), 0.0)).size;
        };
        leaf.cuts = [drawing](Size size) { return drawing->Cut(drawing->Of(size)); };
        leaf.payload = drawing;
        leaf.describe = DescribeTextBlock;
        return Runtime::Leaf(std::move(leaf));
    }
};

struct TextLineView {
    ControlOverlay look;
    //@own: the line measured in its weight, giving way to a narrower proposal
    Runtime::Element body() const {
        if (Runtime::Env<MinimumScaleFactorKey>() < 1.0) return TextBlockView{look, {.limit = 1}, std::nullopt, std::nullopt};
        const std::shared_ptr<const LabelMeasure> measure = Runtime::Env<LabelMeasureKey>();
        const Size size = measure ? TextLineSize(*measure, look, Runtime::Env<DisplayScaleKey>()) : Size{};
        Runtime::LeafOptions leaf;
        leaf.kind = PartKind;
        leaf.sizing = [size](const Runtime::ProposedSize& proposal) { return Size{std::min(size.width, std::max(proposal.width.value_or(size.width), 0.0)), size.height}; };
        if (const std::optional<double> ascent = measure ? measure->Ascent(look.pointSize, look.semibold) : std::nullopt)
            leaf.explicitAlignment = [ascent = *ascent](Runtime::AlignmentKey key, Size) -> std::optional<double> {
                if (key == Runtime::AlignmentKey::Vertical(Runtime::VerticalAlignment::FirstTextBaseline) || key == Runtime::AlignmentKey::Vertical(Runtime::VerticalAlignment::LastTextBaseline)) return ascent;
                return std::nullopt;
            };
        leaf.cuts = [whole = size.width](Size given) { return given.width < whole - 0.5; };
        PartDrawing drawing{look};
        drawing.truncates = true;
        // The whole line's width, which the drawing holds against its frame's.
        drawing.look.squeeze.width = size.width;
        leaf.values = AnimatableColor(look.color);
        leaf.payload = std::make_shared<const PartDrawing>(std::move(drawing));
        leaf.describe = DescribePart;
        return Runtime::Leaf(std::move(leaf));
    }
};

// A text or a symbol whose colour is a level's.
struct LevelView {
    ControlOverlay look;
    HierarchicalLevel level;
    double replace = 0.0;
    //@own: the look in the level's colour under the environment's scheme
    Runtime::Element body() const {
        ControlOverlay colored = look;
        colored.color = LevelColor(level);
        return look.symbol.empty() ? TextLine(std::move(colored)) : Runtime::Element(SymbolImageView{std::move(colored), replace});
    }
};

// The rule's frame: its thickness across the enclosing stack's axis, the other side its shape's.
class DividerLayout final : public Runtime::LayoutSpec {
public:
    //@re D SwiftUI PlainDividerStyle.makeBody(configuration:)
    Size SizeThatFits(const Runtime::ProposedSize& proposal, std::span<Runtime::LayoutChild* const>, const Runtime::LayoutContext& context) const override {
        const Size line = ShapeSize(proposal);
        return context.enclosingAxis == Runtime::Axis::Horizontal ? Size{kThickness, line.height} : Size{line.width, kThickness};
    }
    //@own: the shape fills the rule
    std::vector<Runtime::Placement> Place(const Rect& bounds, const Runtime::ProposedSize&, std::span<Runtime::LayoutChild* const>, const Runtime::LayoutContext&) const override {
        return {{bounds, {bounds.width, bounds.height}}};
    }

private:
    //@re D SwiftUICore EnvironmentValues.dividerThickness.getter
    static constexpr double kThickness = 1.0;
};

// A symbol in the image scale it is described under.
struct ScaledSymbolView {
    std::string name;
    std::optional<double> pointSize;
    HierarchicalLevel level = HierarchicalLevel::Primary;
    std::optional<Color> color;
    //@own: the symbol in its colour, or in its level's
    Runtime::Element body() const {
        const Font font = EnvironmentFont(pointSize);
        const Symbol::GlyphScalars weight = SymbolScalars(font.face.weight, Runtime::Env<ImageScaleKey>());
        return color ? SymbolImage(name, font.pointSize, weight, *color) : LevelSymbol(name, font.pointSize, weight, level);
    }
};

struct DividerView {
    std::optional<Color> color;
    //@re D SwiftUICore SeparatorShapeStyle._apply(to:)
    Runtime::Element body() const {
        ControlOverlay look;
        look.color = color ? *color : HierarchicalColor(HierarchicalLevel::Quaternary, Runtime::Env<AppearanceKey>());
        return Runtime::CustomLayout(std::make_shared<DividerLayout>(), {Shape(ShapeKind::Rectangle, std::move(look))});
    }
};

struct GlassBackgroundDrawing {
    Material::Recipe::GlassConfiguration configuration;
    std::optional<double> cornerRadius;   // none: a capsule
};

struct GlassBackgroundView {
    Material::Recipe::GlassVariant variant;
    std::uint64_t options = 0;
    std::optional<double> cornerRadius = {};
    //@own: the glass's variant and appearance on a leaf as large as it is proposed
    Runtime::Element body() const {
        Runtime::LeafOptions leaf;
        leaf.kind = GlassBackgroundKind;
        leaf.sizing = ShapeSize;
        auto drawing = std::make_shared<GlassBackgroundDrawing>();
        drawing->cornerRadius = cornerRadius;
        drawing->configuration.Variant = variant, drawing->configuration.Options = options;
        drawing->configuration.Appearance = Runtime::Env<AppearanceKey>() == Appearance::Dark ? Material::Recipe::GlassAppearance::Dark : Material::Recipe::GlassAppearance::Light;
        leaf.payload = std::move(drawing);
        return Runtime::Leaf(std::move(leaf));
    }
};

class PressAction final : public Runtime::InputHandler {
public:
    explicit PressAction(std::function<void()> action) : action_(std::move(action)) {}
    //@own: the press is the choice
    void OnPointer(Runtime::PointerPhase phase, Point, Size, int, Runtime::KeyModifiers) override {
        if (phase == Runtime::PointerPhase::Down && action_) action_();
    }

private:
    std::function<void()> action_;
};

class TapAction final : public Runtime::InputHandler {
public:
    TapAction(std::function<void()> action, std::function<void(bool)> pressed, std::function<void(bool)> hovered)
        : action_(std::move(action)), pressed_(std::move(pressed)), hovered_(std::move(hovered)) {}
    //@own: a press let go of on the view; the pointer over it and gone
    void OnPointer(Runtime::PointerPhase phase, Point point, Size size, int, Runtime::KeyModifiers) override {
        using Phase = Runtime::PointerPhase;
        if (hovered_ && (phase == Phase::Move || phase == Phase::Leave)) hovered_(phase == Phase::Move);
        if (phase == Phase::Move || phase == Phase::Drag || phase == Phase::Leave) return;
        if (pressed_) pressed_(phase == Phase::Down);
        if (phase == Phase::Up && action_ && point.x >= 0.0 && point.y >= 0.0 && point.x < size.width && point.y < size.height) action_();
    }

private:
    std::function<void()> action_;
    std::function<void(bool)> pressed_, hovered_;
};

} // namespace

//@own: the line's height, and its width in the weight
Size TextLineSize(const LabelMeasure& measure, const ControlOverlay& look, double scale) {
    return measure.MeasureIn(look.text, look.pointSize, FaceOf(look), scale);
}

//@own: a key of the image's own for as long as it lives: the weak reference keeps another image from being taken for it
std::string KeyOf(const std::shared_ptr<const Image>& image) {
    static std::mutex mutex;
    static std::map<std::weak_ptr<const Image>, std::uint64_t, std::owner_less<>> keys;
    static std::uint64_t last = 0;
    const std::scoped_lock lock(mutex);
    if (const auto found = keys.find(image); found != keys.end()) return "image " + std::to_string(found->second);
    std::erase_if(keys, [](const auto& kept) { return kept.first.expired(); });
    keys.emplace(image, ++last);
    return "image " + std::to_string(last);
}

//@own: see the header
std::string SymbolWords(std::string name) {
    std::ranges::replace(name, '.', ' ');
    return name;
}

//@own: see the header
Runtime::Element SymbolImage(ControlOverlay look) { return SymbolImageView{std::move(look)}; }

//@own: see the header
Runtime::Element SymbolImage(std::string name, double pointSize, const Symbol::GlyphScalars& weight, const Color& color) {
    ControlOverlay look;
    look.symbol = std::move(name), look.pointSize = pointSize, look.weight = weight, look.color = color;
    return SymbolImage(std::move(look));
}

//@own: see the header
Runtime::Element SymbolImage(std::string name, std::optional<double> pointSize, HierarchicalLevel level) { return ScaledSymbolView{std::move(name), pointSize, level, std::nullopt}; }

//@own: see the header
Runtime::Element SymbolImage(std::string name, std::optional<double> pointSize, const Color& color) { return ScaledSymbolView{std::move(name), pointSize, HierarchicalLevel::Primary, color}; }

//@own: see the header
Runtime::Element TextLine(ControlOverlay look) { return TextLineView{std::move(look)}; }

//@own: see the header
Runtime::Element TextLine(std::string text, double pointSize, const Color& color, bool semibold) {
    ControlOverlay look;
    look.text = std::move(text), look.pointSize = pointSize, look.color = color, look.semibold = semibold;
    return TextLine(std::move(look));
}

//@own: see the header
Runtime::Element LevelText(ControlOverlay look, HierarchicalLevel level) { return LevelView{std::move(look), level}; }

//@own: see the header
Runtime::Element TextBlock(ControlOverlay look, const TextBlockStyle& style) { return TextBlockView{std::move(look), style, std::nullopt, std::nullopt}; }

//@own: see the header
Runtime::Element LevelBlock(ControlOverlay look, HierarchicalLevel level, const TextBlockStyle& style) { return TextBlockView{std::move(look), style, std::nullopt, level}; }

//@own: see the header
Runtime::Element EditedText(ControlOverlay look, TextCaret caret) { return TextBlockView{std::move(look), {}, caret, std::nullopt}; }

//@own: see the header
Runtime::Element LevelSymbol(std::string name, double pointSize, const Symbol::GlyphScalars& weight, HierarchicalLevel level, double replace) {
    ControlOverlay look;
    look.symbol = std::move(name), look.pointSize = pointSize, look.weight = weight;
    return LevelView{std::move(look), level, replace};
}

//@own: see the header
Runtime::Element Shape(ShapeKind kind, ControlOverlay look) {
    PartDrawing drawing{std::move(look)};
    drawing.capsule = kind == ShapeKind::Capsule || kind == ShapeKind::Circle;
    if (kind == ShapeKind::Rectangle) drawing.look.cornerRadius = 0.0;
    return PartLeaf(std::move(drawing), kind == ShapeKind::Circle ? CircleSize : ShapeSize);
}

//@own: see the header
Runtime::Element Shape(ShapeKind kind, const Color& color, double cornerRadius) {
    ControlOverlay look;
    look.color = color, look.cornerRadius = cornerRadius, look.continuous = kind == ShapeKind::RoundedRectangle;
    return Shape(kind, std::move(look));
}

//@own: see the header
Runtime::Element Picture(ControlOverlay look) { return PartLeaf({std::move(look)}, ShapeSize); }

//@own: see the header
Runtime::Element Picture(std::shared_ptr<const Image> image, double cornerRadius) {
    ControlOverlay look;
    look.cornerRadius = cornerRadius;
    if (image) look.pictureKey = KeyOf(image), look.picture = std::move(image);
    return Picture(std::move(look));
}

//@own: see the header
Runtime::Element Divider(std::optional<Color> color) { return DividerView{color}; }

//@own: see the header
Runtime::Element GlassBackground(Material::Recipe::GlassVariant variant, std::uint64_t options, std::optional<double> cornerRadius) { return GlassBackgroundView{variant, options, cornerRadius}; }

//@own: see the header
Runtime::Element Drawn(DrawnLeaf drawn, std::function<Size(const Runtime::ProposedSize&)> sizing, bool mirrors) {
    Runtime::LeafOptions leaf;
    leaf.kind = DrawnKind, leaf.mirrors = mirrors;
    leaf.sizing = std::move(sizing);
    leaf.payload = std::make_shared<const DrawnLeaf>(std::move(drawn));
    return Runtime::Leaf(std::move(leaf));
}

//@own: see the header
Runtime::Element Area(std::shared_ptr<Runtime::InputHandler> input) {
    Runtime::LeafOptions leaf;
    leaf.kind = AreaKind;
    leaf.sizing = ShapeSize;
    leaf.input = std::move(input);
    return Runtime::Leaf(std::move(leaf));
}

//@own: see the header
Runtime::Element PressArea(std::function<void()> action) { return Area(std::make_shared<PressAction>(std::move(action))); }

//@own: see the header
Runtime::Element TapArea(std::function<void()> action, std::function<void(bool)> pressed, std::function<void(bool)> hovered) {
    return Area(std::make_shared<TapAction>(std::move(action), std::move(pressed), std::move(hovered)));
}

//@own: see the header
ControlOverlay PartOf(const Runtime::DrawItem& item, Point origin) {
    const auto& drawing = *static_cast<const PartDrawing*>(item.payload.get());
    ControlOverlay part = drawing.look;
    part.frame = {origin.x + item.frame.x, origin.y + item.frame.y, item.frame.width, item.frame.height};
    if (drawing.capsule) part.cornerRadius = std::min(item.frame.width, item.frame.height) * 0.5;
    // A corner is half of a side at the most.
    part.cornerRadius = std::min(part.cornerRadius, std::min(item.frame.width, item.frame.height) * 0.5);
    // What turns, turns about its frame's middle (rotationEffect's anchor).
    if (part.rotation != 0.0) part.pivot = {part.frame.x + part.frame.width * 0.5, part.frame.y + part.frame.height * 0.5};
    // A line that has its whole width is drawn as it is.
    if (drawing.truncates) part.squeeze.width = part.squeeze.width && item.frame.width < *part.squeeze.width ? std::optional(item.frame.width) : std::nullopt;
    if (item.values != item.targets) part.color = ColorOfAnimatable(item.values);
    part.opacity *= Runtime::ShownOpacity(item);
    if (item.clip) part.clip = Rect{origin.x + item.clip->frame.x, origin.y + item.clip->frame.y, item.clip->frame.width, item.clip->frame.height}, part.clipRadius = item.clip->cornerRadius;
    return part;
}

//@own: see the header
void SymbolReplaces::Take(Runtime::DrawSpan list) {
    for (auto& [node, kept] : kept_) kept.there = false;
    for (const Runtime::DrawItem& item : list) {
        if (item.payload == nullptr) continue;
        std::string symbol;
        double lasts = 0.0;
        if (item.kind == PartKind) {
            const auto& drawing = *static_cast<const PartDrawing*>(item.payload.get());
            symbol = drawing.look.symbol, lasts = drawing.replace;
        } else if (item.kind == GlassButtonKind) {
            const auto& drawing = *static_cast<const GlassButtonDrawing*>(item.payload.get());
            symbol = drawing.systemImage.value_or(""), lasts = drawing.replace;
        }
        if (!(lasts > 0.0)) continue;
        Kept& kept = kept_[item.node];
        if (!kept.symbol.empty() && !symbol.empty() && kept.symbol != symbol) kept.runs.push_back({kept.symbol, 0.0});
        kept.symbol = std::move(symbol), kept.lasts = lasts, kept.there = true;
    }
    std::erase_if(kept_, [](const auto& entry) { return !entry.second.there; });
}

//@own: each run on, those that are over forgotten
void SymbolReplaces::Advance(double seconds) {
    for (auto& [node, kept] : kept_) {
        for (SymbolChange& run : kept.runs) run.elapsed += seconds;
        std::erase_if(kept.runs, [&](const SymbolChange& run) { return run.elapsed >= kept.lasts; });
    }
}

//@own: whether one runs
bool SymbolReplaces::Running() const {
    return std::ranges::any_of(kept_, [](const auto& entry) { return !entry.second.runs.empty(); });
}

//@own: a leaf's runs
std::vector<SymbolChange> SymbolReplaces::Of(std::uint64_t node) const {
    const auto found = kept_.find(node);
    return found == kept_.end() ? std::vector<SymbolChange>{} : found->second.runs;
}

//@own: see the header
void AppendPrimitives(Runtime::DrawSpan list, Point origin, std::vector<ControlOverlay>& parts, const SymbolReplaces* replaces) {
    for (const Runtime::DrawItem& item : list) {
        if (item.payload == nullptr) continue;
        if (item.kind == PartKind) {
            parts.push_back(PartOf(item, origin));
            if (replaces) parts.back().changes = replaces->Of(item.node);
        } else if (item.kind == TextBlockKind) AppendTextBlock(*static_cast<const TextBlockDrawing*>(item.payload.get()), item, origin, parts);
        else if (item.kind == TextKind) AppendText(item, origin, parts);
    }
}

//@own: each such leaf's own parts, cut by what the leaf is in
bool AppendDrawn(Runtime::DrawSpan list, Point origin, std::optional<double> time, double scale, std::vector<ControlOverlay>& parts) {
    bool moving = false;
    for (const Runtime::DrawItem& item : list) {
        if (item.kind != DrawnKind || item.payload == nullptr) continue;
        const ContainerCut cut(item, origin, parts);
        moving = static_cast<const DrawnLeaf*>(item.payload.get())->draw(item, origin, time, scale, parts) || moving;
    }
    return moving;
}

// NSToolbarPlatterView's glass and glassEffect's capsule are the same shape: the radius half the height, the corners continuous.
//@own: see the header
void AppendGlassBackgrounds(Runtime::DrawSpan list, Point origin, double scale, std::vector<ControlGlass>& glasses) {
    for (const Runtime::DrawItem& item : list) {
        if (item.kind != GlassBackgroundKind || item.payload == nullptr) continue;
        GlassShape shape;
        const auto& drawing = *static_cast<const GlassBackgroundDrawing*>(item.payload.get());
        shape.configuration = drawing.configuration;
        shape.configuration.Width = item.frame.width, shape.configuration.Height = item.frame.height;
        shape.configuration.CornerRadius = drawing.cornerRadius.value_or(std::min(item.frame.width, item.frame.height) * 0.5), shape.configuration.CornerCurve = 1;
        shape.x = (origin.x + item.frame.x) * scale, shape.y = (origin.y + item.frame.y) * scale, shape.scale = scale;
        shape.container = ContainerBoundsOf(item, origin);
        ControlGlass glass{shape, std::nullopt, {}};
        glass.opacity = Runtime::ShownOpacity(item);
        glasses.push_back(std::move(glass));
    }
}

} // namespace Glassier::Components
