#include <Glassier/Components/Button.h>
#include <Glassier/Components/ButtonBorderShape.h>
#include <Glassier/Components/ColorWell.h>
#include <Glassier/Components/PressInput.h>

#include "ColorWellStyles.h"

#include <algorithm>
#include <format>
#include <memory>
#include <utility>

namespace Glassier::Components {

namespace {

//@own: a size class as the tables' index
std::size_t IndexOf(MacSizeClass sizeClass) { return static_cast<std::size_t>(sizeClass); }

//@own: the well's outer corner radius: ResolvedControlBorderShape's rounded rectangle of the control size, or the one the view chose
double OuterRadius(const ColorWellDrawing& drawing, Size size) {
    const double most = std::min(size.width, size.height) * 0.5;
    return std::min(drawing.radius.value_or(RoundedRectangleRadius(drawing.controlSize)), most);
}

// The press, with the keys held at its end.
class WellInput final : public PressInput {
public:
    //@own: a press whose action is told the modifiers
    WellInput(Runtime::State<bool> highlighted, std::function<void(Runtime::KeyModifiers)> action, bool enabled, FocusShape focus)
        : WellInput(std::move(highlighted), std::move(action), std::make_shared<Runtime::KeyModifiers>(), enabled, focus) {}
    //@own: see PressInput
    void OnPointer(Runtime::PointerPhase phase, Point point, Size size, int clicks, Runtime::KeyModifiers modifiers) override {
        *held_ = modifiers;
        PressInput::OnPointer(phase, point, size, clicks, modifiers);
    }
    //@own: see PressInput
    bool OnKey(Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers modifiers) override {
        *held_ = modifiers;
        return PressInput::OnKey(key, phase, modifiers);
    }

private:
    //@own: the modifiers shared with the action
    WellInput(Runtime::State<bool> highlighted, std::function<void(Runtime::KeyModifiers)> action, std::shared_ptr<Runtime::KeyModifiers> held, bool enabled, FocusShape focus)
        : PressInput(std::move(highlighted), [action = std::move(action), held] { if (action) action(*held); }, enabled, focus), held_(held) {}
    std::shared_ptr<Runtime::KeyModifiers> held_;
};

//@own: a colour in sRGB
std::string Words(const Color& color) {
    const auto byte = [](float c) { return static_cast<int>(std::lround(std::clamp(c, 0.0f, 1.0f) * 255.0f)); };
    return std::format("rgb {} {} {}", byte(color.r), byte(color.g), byte(color.b));
}

//@own: a button that opens the panel, at its colour
void Describe(const Runtime::DrawItem& item, Runtime::AccessibilityNode& node) {
    const auto& d = *static_cast<const ColorWellDrawing*>(item.payload.get());
    node.role = Runtime::AccessibilityRole::ColorWell, node.enabled = d.interaction != InteractionState::Disabled;
    node.value = Words(d.color);
    node.press = Runtime::AccessibilityPress(item);
}

} // namespace

//@own: see the header
std::shared_ptr<Runtime::InputHandler> ColorWellPress(Runtime::State<bool> highlighted, std::function<void(Runtime::KeyModifiers)> action, bool enabled, Runtime::InputHandler::FocusShape focus) {
    return std::make_shared<WellInput>(std::move(highlighted), std::move(action), enabled, focus);
}

//@own: see the header
Runtime::AccessibilityProperties ColorWellSaid(const Color& color, std::function<void()> press) {
    return {.value = Words(color), .role = Runtime::AccessibilityRole::ColorWell, .press = std::move(press)};
}

// The frame is ideal only (min and max nil): the well keeps its ideal size whatever it is offered. It looks the same under the pointer.
//@re D DesignLibrary DesignLibrary.MacColorWellBasicEngineering.body_getter
Runtime::Element ColorWellView::body() {
    auto drawing = std::make_shared<ColorWellDrawing>();
    const bool enabled = Runtime::Env<IsEnabledKey>();
    drawing->color = color, drawing->active = active;
    drawing->interaction = !enabled ? InteractionState::Disabled : *highlighted ? InteractionState::Pressed : InteractionState::Idle;
    drawing->controlSize = Runtime::Env<ControlSizeKey>();
    drawing->sizeClass = MacSizeClassOf(drawing->controlSize);
    drawing->appearance = Runtime::Env<AppearanceKey>();
    drawing->appearsActive = Runtime::Env<AppearsActiveKey>();
    Size size{ColorWellWidths[IndexOf(drawing->sizeClass)], ColorWellHeights[IndexOf(drawing->sizeClass)]};
    drawing->radius = ColorWellRadius(size);
    const double radius = OuterRadius(*drawing, size);
    // A colour with an alpha is over the swatch's halves, which are no part of a control.
    drawing->swatch = color.a >= 1.0f;
    std::function<void(Runtime::KeyModifiers)> press = pressed;
    if (!press) press = [action = action](Runtime::KeyModifiers) { if (action) action(); };
    Runtime::LeafOptions leaf;
    leaf.kind = ColorWellKind;
    leaf.sizing = [size](const Runtime::ProposedSize&) { return size; };
    leaf.input = std::make_shared<WellInput>(highlighted, std::move(press), enabled, PressInput::FocusShape{{0.0, 0.0, size.width, size.height}, radius});
    leaf.payload = std::move(drawing);
    leaf.describe = Describe;
    if (color.a >= 1.0f) return Runtime::Leaf(std::move(leaf));
    constexpr double kSplit = 3.0;
    return Runtime::Leaf(std::move(leaf)).Overlay(ColorSwatch(color, kSplit, std::max(0.0, radius - ColorWellInset)).Padding(ColorWellInset));
}

// The background is MacControlFill of the well's shape: the tint (kind 1) while the well is active in a window that appears so, else
// hierarchical (kind 3), filled when active (sub_195E07D6C). The swatch is the colour clipped to the shape inset 3 (ContainerRelativeShape), at
// 0.5 when disabled. The stroke is ControlBorderShapeStyle at 1 point inside the inner shape, its visibility forced to 1: black in light, white
// in dark at 0.125, halved disabled, plusDarker in light and plusLighter in dark (PushButton.md).
//@re D DesignLibrary sub_195E07040
void AppendColorWells(Runtime::DrawSpan list, Point origin, std::vector<ControlOverlay>& parts) {
    for (const Runtime::DrawItem& item : list) {
        if (item.kind != ColorWellKind || item.payload == nullptr) continue;
        const ContainerCut cut(item, origin, parts);
        const auto& d = *static_cast<const ColorWellDrawing*>(item.payload.get());
        const Rect well{origin.x + item.frame.x, origin.y + item.frame.y, item.frame.width, item.frame.height};
        const double outer = OuterRadius(d, {well.width, well.height});
        const bool tinted = d.active && d.appearsActive;
        AppendControlFill(parts, well, outer, tinted ? ControlFillKind::Tint : ControlFillKind::Hierarchical, d.interaction, d.active, d.appearance);
        if (!d.swatch) continue;
        const Rect inner{well.x + ColorWellInset, well.y + ColorWellInset, well.width - 2.0 * ColorWellInset, well.height - 2.0 * ColorWellInset};
        const double innerRadius = std::max(0.0, outer - ColorWellInset);
        ControlOverlay swatch;
        swatch.frame = inner, swatch.cornerRadius = innerRadius, swatch.continuous = true;
        swatch.color = {d.color.r, d.color.g, d.color.b, 1.0f};
        swatch.opacity = d.color.a * (d.interaction == InteractionState::Disabled ? ColorWellDisabledOpacity : 1.0);
        parts.push_back(std::move(swatch));
        const bool dark = d.appearance == Appearance::Dark;
        ControlOverlay border;
        border.frame = inner, border.cornerRadius = innerRadius, border.continuous = true, border.ring = 1.0;
        border.color = dark ? Color{1.0f, 1.0f, 1.0f, 1.0f} : Color{0.0f, 0.0f, 0.0f, 1.0f};
        border.opacity = 0.125 * (d.interaction == InteractionState::Disabled ? 0.5 : 1.0);
        border.plusLighter = dark, border.plusDarker = !dark;
        parts.push_back(std::move(border));
    }
}

} // namespace Glassier::Components
