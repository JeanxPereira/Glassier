#include <Glassier/Components/PushButton.h>

#include "Components/Control/Baseline.h"
#include "Components/Phone/PhoneControl.h"

#include <Glassier/Components/ButtonBorderShape.h>
#include <Glassier/Components/ControlArt.h>
#include <Glassier/Components/HierarchicalColors.h>
#include <Glassier/Components/Idiom.h>
#include <Glassier/Components/Primitives.h>
#include <Glassier/Components/SheetToolbar.h>

#include <algorithm>
#include <memory>
#include <utility>

namespace Glassier::Components {

namespace {

//@re D AppKit -[NSButtonCell accessibilityRoleAttribute]
void Describe(const Runtime::DrawItem& item, Runtime::AccessibilityNode& node) {
    const auto& d = *static_cast<const PushButtonDrawing*>(item.payload.get());
    node.role = d.on ? Runtime::AccessibilityRole::CheckBox : Runtime::AccessibilityRole::Button, node.enabled = d.interaction != InteractionState::Disabled;
    node.label = d.title.empty() && d.symbol ? SymbolWords(*d.symbol) : d.title;
    if (d.on) node.checked = *d.on ? 1 : 0;
    node.press = Runtime::AccessibilityPress(item);
}

// The press, and whether the pointer is over the button.
class HoverInput final : public PressInput {
public:
    //@own: the press's input with the hover's State
    HoverInput(Runtime::State<bool> hovered, Runtime::State<bool> highlighted, std::function<void()> action, bool enabled, FocusShape focus)
        : PressInput(std::move(highlighted), std::move(action), enabled, focus), hovered_(std::move(hovered)) {}

    //@own: over the button by the place of every event but the ones that say it left
    void OnPointer(Runtime::PointerPhase phase, Point point, Size size, int clicks, Runtime::KeyModifiers modifiers) override {
        const bool over = phase != Runtime::PointerPhase::Leave && phase != Runtime::PointerPhase::Cancel && point.x >= 0.0 && point.y >= 0.0 && point.x < size.width && point.y < size.height;
        if (*hovered_ != over) hovered_ = over;
        PressInput::OnPointer(phase, point, size, clicks, modifiers);
    }

private:
    Runtime::State<bool> hovered_;
};

} // namespace

//@re D DesignLibrary DesignLibrary.MacPushButton.body_getter
Runtime::Element PushButtonView::body() {
    // Seam PhoneButtonDestructive: a button that destroys has no colour of its own here.
    if (Runtime::Env<InterfaceIdiomKey>() == InterfaceIdiom::Phone)
        return PhoneButton(title, action, {.prominent = prominent || Runtime::Env<SheetButtonKey>() == SheetButton::Default, .symbol = symbol, .on = on, .fills = fills});
    auto drawing = std::make_shared<PushButtonDrawing>();
    const bool enabled = Runtime::Env<IsEnabledKey>();
    const std::optional<ButtonStyle> style = Runtime::Env<ButtonStyleKey>();
    const bool hides = style && style->kind == ButtonStyle::Kind::AccessoryBar;
    drawing->title = title, drawing->symbol = symbol, drawing->on = on;
    const SheetButton place = Runtime::Env<SheetButtonKey>();
    drawing->prominence = prominent || place == SheetButton::Default ? TintProminence::Increased : TintProminence::None;
    drawing->interaction = !enabled ? InteractionState::Disabled : *highlighted ? InteractionState::Pressed : InteractionState::Idle;
    drawing->controlSize = Runtime::Env<ControlSizeKey>();
    drawing->appearance = Runtime::Env<AppearanceKey>();
    drawing->appearsActive = Runtime::Env<AppearsActiveKey>();
    drawing->bordered = !hides || on.value_or(false) || (enabled && (*highlighted || (*hovered && drawing->appearsActive)));
    if (const auto art = Runtime::Env<ControlArtKey>(); art && cautions && drawing->prominence == TintProminence::None)
        drawing->caution = art->SystemColor("systemRedColor", drawing->appearance);
    std::vector<std::string> seams;
    Runtime::LeafOptions leaf;
    if (const auto measure = Runtime::Env<LabelMeasureKey>()) {
        const double points = GlassButtonLabelFontSize(drawing->controlSize), scale = Runtime::Env<DisplayScaleKey>();
        if (!title.empty() || !symbol) drawing->titleSize = measure->Measure(title, points, scale, seams);
        if (symbol) drawing->symbolSize = measure->MeasureSymbol(*symbol, points, scale, seams).value_or(Size{});
        const double line = title.empty() && symbol ? measure->Measure("X", points, scale, seams).height : 0.0;
        const double gap = symbol && !title.empty() ? GlassButtonLabelIconSpacing : 0.0;
        drawing->label = {drawing->symbolSize.width + gap + drawing->titleSize.width, std::max({drawing->titleSize.height, line, symbol ? drawing->symbolSize.height : 0.0})};
        leaf.explicitAlignment = MiddleLine(measure.get(), points, std::max(drawing->titleSize.height, line));
    }
    const MacSizeClass sizeClass = MacSizeClassOf(drawing->controlSize);
    const BorderShape shape = drawing->shape = ControlBorderShape(drawing->controlSize);
    const double least = GlassButtonMinLength(sizeClass, shape), ideal = GlassButtonIdealLength(sizeClass, shape);
    const Size label = drawing->label;
    const double height = label.height + 2.0 * GlassButtonVerticalPadding(sizeClass);
    leaf.kind = PushButtonKind;
    // FlexiblePaddingLayout: the ideal padding, down to the least where less is proposed.
    leaf.sizing = [label, least, ideal, height, fills = fills || place != SheetButton::None](const Runtime::ProposedSize& proposal) {
        const double wide = label.width + 2.0 * ideal, narrow = label.width + 2.0 * least;
        return Size{proposal.width ? std::clamp(*proposal.width, narrow, fills ? std::max(wide, *proposal.width) : wide) : wide, height};
    };
    const PressInput::FocusShape focus{{}, BorderShapeCornerRadius(shape, drawing->controlSize, {0.0, 0.0, label.width, height})};
    if (hides) leaf.input = std::make_shared<HoverInput>(hovered, highlighted, action, enabled, focus);
    else leaf.input = std::make_shared<PressInput>(highlighted, action, enabled, focus);
    leaf.payload = std::move(drawing);
    leaf.describe = Describe;
    return Runtime::Leaf(std::move(leaf));
}

//@own: Button(title) { action } in the bordered style
Runtime::Element PushButton(std::string title, std::function<void()> action, bool prominent) {
    return PushButtonView{std::move(title), std::move(action), prominent};
}

//@own: Button(title, systemImage:) { action } in the bordered style
Runtime::Element PushButton(std::string title, std::string systemImage, std::function<void()> action, bool prominent) {
    return PushButtonView{.title = std::move(title), .action = std::move(action), .prominent = prominent, .symbol = std::move(systemImage)};
}

namespace {

// The binding is read as the body runs, so the button follows it.
struct ToggleButtonView {
    std::string title;
    std::optional<std::string> symbol;
    Runtime::Binding<bool> on;
    //@own: a push button that turns the value over
    Runtime::Element body() const {
        return PushButtonView{.title = title, .action = [on = on] { on.Set(!on.Get()); }, .symbol = symbol, .on = on.Get()};
    }
};

} // namespace

//@own: Toggle(title, isOn:) in the button style
Runtime::Element ToggleButton(std::string title, Runtime::Binding<bool> on) { return ToggleButtonView{std::move(title), std::nullopt, std::move(on)}; }

//@own: Toggle(title, systemImage:, isOn:) in the button style
Runtime::Element ToggleButton(std::string title, std::string systemImage, Runtime::Binding<bool> on) {
    return ToggleButtonView{std::move(title), std::move(systemImage), std::move(on)};
}

//@own: the list's push buttons: the fill, then the label centred
void AppendPushButtons(Runtime::DrawSpan list, Point origin, std::vector<ControlOverlay>& parts) {
    for (const Runtime::DrawItem& item : list) {
        if (item.kind != PushButtonKind || item.payload == nullptr) continue;
        const ContainerCut cut(item, origin, parts);
        const auto& drawing = *static_cast<const PushButtonDrawing*>(item.payload.get());
        const Rect frame{origin.x + item.frame.x, origin.y + item.frame.y, item.frame.width, item.frame.height};
        if (drawing.caution)
            parts.push_back({frame, BorderShapeCornerRadius(drawing.shape, drawing.controlSize, frame), DestructiveFillColor(*drawing.caution, drawing.interaction, drawing.appearance), 1.0, {}});
        else if (drawing.bordered)
            AppendControlFill(parts, frame, BorderShapeCornerRadius(drawing.shape, drawing.controlSize, frame),
                              PushButtonFillKind(drawing.prominence, drawing.appearsActive), drawing.interaction, drawing.on.value_or(false), drawing.appearance);
        const Color color = drawing.caution ? *drawing.caution : !drawing.bordered && drawing.interaction != InteractionState::Disabled
                                ? HierarchicalColor(HierarchicalLevel::Secondary, drawing.appearance)
                                : PushButtonLabelColor(drawing.prominence, drawing.interaction, drawing.appearsActive, drawing.appearance);
        const double left = frame.x + (frame.width - drawing.label.width) * 0.5, middle = frame.y + frame.height * 0.5, points = GlassButtonLabelFontSize(drawing.controlSize);
        if (drawing.symbol) {
            ControlOverlay symbol;
            symbol.frame = {left, middle - drawing.symbolSize.height * 0.5, drawing.symbolSize.width, drawing.symbolSize.height};
            symbol.color = color, symbol.symbol = *drawing.symbol, symbol.pointSize = points;
            parts.push_back(std::move(symbol));
        }
        if (drawing.title.empty()) continue;
        ControlOverlay label;
        label.frame = {left + drawing.label.width - drawing.titleSize.width, middle - drawing.titleSize.height * 0.5, drawing.titleSize.width, drawing.titleSize.height};
        label.color = color, label.text = drawing.title, label.pointSize = points;
        parts.push_back(std::move(label));
    }
}

} // namespace Glassier::Components
