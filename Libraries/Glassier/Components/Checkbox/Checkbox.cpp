#include <Glassier/Components/Checkbox.h>

#include "Components/Control/Baseline.h"

#include <Glassier/Components/HierarchicalColors.h>
#include <Glassier/Symbol/Name.h>

#include <algorithm>
#include <cstddef>
#include <memory>
#include <utility>

namespace Glassier::Components {

namespace {

//@own: a size class as the tables' index
std::size_t IndexOf(MacSizeClass sizeClass) { return static_cast<std::size_t>(sizeClass); }

// Disabled .tertiary; in an active window AutomaticContrastForegroundStyle over the accent; else .primary.
//@re D DesignLibrary DesignLibrary.MacCheckBoxAndRadioGlyphStyle.resolve
Color GlyphColor(const CheckboxDrawing& d) {
    if (d.interaction == InteractionState::Disabled) return HierarchicalColor(HierarchicalLevel::Tertiary, d.appearance);
    if (d.appearsActive) return AutomaticContrast(AccentColor(d.appearance));
    return HierarchicalColor(HierarchicalLevel::Primary, d.appearance);
}

//@re D AppKit -[NSButtonCell accessibilityRoleAttribute]
void Describe(const Runtime::DrawItem& item, Runtime::AccessibilityNode& node) {
    const auto& d = *static_cast<const CheckboxDrawing*>(item.payload.get());
    node.role = d.radio ? Runtime::AccessibilityRole::RadioButton : Runtime::AccessibilityRole::CheckBox;
    node.label = d.title, node.enabled = d.interaction != InteractionState::Disabled;
    node.checked = d.value == CheckValue::Off ? 0 : d.value == CheckValue::On ? 1 : 2;
    if (d.radio) node.selected = d.value == CheckValue::On;
    node.press = Runtime::AccessibilityPress(item);
}

} // namespace

//@re D DesignLibrary DesignLibrary.MacRadioButtonGlyph.body_getter
double RadioDotSize(MacSizeClass sizeClass) {
    if (sizeClass == MacSizeClass::MiniCompatibility) return 3.5;
    return sizeClass == MacSizeClass::Mini ? 4.0 : 5.0;
}

//@re D DesignLibrary DesignLibrary.MacLabeledCheckboxAndRadioTrailing.body_getter
Runtime::Element CheckboxView::body() {
    auto drawing = std::make_shared<CheckboxDrawing>();
    const bool enabled = Runtime::Env<IsEnabledKey>();
    drawing->title = title, drawing->value = value, drawing->radio = radio;
    drawing->interaction = !enabled ? InteractionState::Disabled : *highlighted ? InteractionState::Pressed : InteractionState::Idle;
    drawing->controlSize = Runtime::Env<ControlSizeKey>();
    drawing->sizeClass = MacSizeClassOf(drawing->controlSize);
    drawing->appearance = Runtime::Env<AppearanceKey>();
    drawing->appearsActive = Runtime::Env<AppearsActiveKey>();
    std::vector<std::string> seams;
    const auto measure = Runtime::Env<LabelMeasureKey>();
    if (measure && !title.empty())
        drawing->label = measure->Measure(title, GlassButtonLabelFontSize(drawing->controlSize), Runtime::Env<DisplayScaleKey>(), seams);
    const double side = CheckboxSides[IndexOf(drawing->sizeClass)];
    const Size size{side + (title.empty() ? 0.0 : CheckboxTitleSpacing + drawing->label.width), std::max(side, drawing->label.height)};
    Runtime::LeafOptions leaf;
    leaf.kind = CheckboxKind;
    if (!title.empty()) leaf.explicitAlignment = MiddleLine(measure.get(), GlassButtonLabelFontSize(drawing->controlSize), drawing->label.height);
    leaf.sizing = [size](const Runtime::ProposedSize&) { return size; };
    leaf.input = std::make_shared<PressInput>(highlighted, action, enabled,
                                              PressInput::FocusShape{{0.0, (size.height - side) * 0.5, side, side}, radio ? side * 0.5 : CheckboxRadii[IndexOf(drawing->sizeClass)]});
    leaf.payload = std::move(drawing);
    leaf.describe = Describe;
    return Runtime::Leaf(std::move(leaf));
}

//@own: a checkbox whose click asks for the other value (a mixed one is turned on)
Runtime::Element Checkbox(std::string title, bool on, std::function<void(bool)> action) {
    std::function<void()> click;
    if (action) click = [action = std::move(action), on] { action(!on); };
    return CheckboxView{std::move(title), on ? CheckValue::On : CheckValue::Off, std::move(click)};
}

//@own: a radio button
Runtime::Element RadioButton(std::string title, bool on, std::function<void()> action) {
    return CheckboxView{std::move(title), on ? CheckValue::On : CheckValue::Off, std::move(action), true};
}

// The box's fill is the tint when the value is not off, the window looks active and the control is enabled, else the hierarchical one,
// filled when the value is not off (sub_195DDFF8C). The title's baseline alignment with the box is taken as their centres (seam
// CheckboxBaseline).
//@re D DesignLibrary DesignLibrary.MacCheckboxAndRadio.body_getter
void AppendCheckboxes(Runtime::DrawSpan list, Point origin, std::vector<ControlOverlay>& parts) {
    for (const Runtime::DrawItem& item : list) {
        if (item.kind != CheckboxKind || item.payload == nullptr) continue;
        const ContainerCut cut(item, origin, parts);
        const auto& d = *static_cast<const CheckboxDrawing*>(item.payload.get());
        const std::size_t i = IndexOf(d.sizeClass);
        const double side = CheckboxSides[i];
        const Rect box{origin.x + item.frame.x, origin.y + item.frame.y + (item.frame.height - side) * 0.5, side, side};
        const bool set = d.value != CheckValue::Off;
        const bool tinted = set && d.appearsActive && d.interaction != InteractionState::Disabled;
        AppendControlFill(parts, box, d.radio ? side * 0.5 : CheckboxRadii[i], tinted ? ControlFillKind::Tint : ControlFillKind::Hierarchical, d.interaction, set,
                          d.appearance);
        const auto centred = [&](double width, double height) {
            return Rect{box.x + (side - width) * 0.5, box.y + (side - height) * 0.5, width, height};
        };
        const Color color = GlyphColor(d);
        if (d.value == CheckValue::Mixed) {
            const Size dash = CheckMixedSizes[i];
            parts.push_back({centred(dash.width, dash.height), dash.height * 0.5, color, 1.0, {}});
        } else if (set && d.radio) {
            const double dot = RadioDotSize(d.sizeClass);
            parts.push_back({centred(dot, dot), dot * 0.5, color, 1.0, {}});
        } else if (set) {
            ControlOverlay mark;
            mark.frame = box, mark.color = color, mark.symbol = "checkmark"_symbol, mark.pointSize = CheckmarkFontSizes[i];
            mark.weight = CheckmarkFontSizes[i] == 13.0 ? Symbol::MediumBoldScalars : Symbol::MediumHeavyScalars;
            parts.push_back(std::move(mark));
        }
        if (d.title.empty()) continue;
        ControlOverlay label;
        label.frame = {box.x + side + CheckboxTitleSpacing, origin.y + item.frame.y + (item.frame.height - d.label.height) * 0.5, d.label.width, d.label.height};
        label.color = HierarchicalColor(d.interaction == InteractionState::Disabled ? HierarchicalLevel::Tertiary : HierarchicalLevel::Primary, d.appearance);
        label.text = d.title, label.pointSize = GlassButtonLabelFontSize(d.controlSize);
        parts.push_back(std::move(label));
    }
}

} // namespace Glassier::Components
