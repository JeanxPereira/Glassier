#include "PhoneControl.h"

#include "Components/Control/Baseline.h"

#include <Glassier/Components/GlassButtonMetrics.h>
#include <Glassier/Components/HierarchicalColors.h>
#include <Glassier/Components/Idiom.h>
#include <Glassier/Components/PressInput.h>
#include <Glassier/Components/Primitives.h>
#include <Glassier/Runtime/Accessibility.h>

#include <algorithm>
#include <memory>
#include <utility>

namespace Glassier::Components {

namespace {

// A colour a button is pressed in: lighter in a light appearance, under some white in a dark one.
//@re D UIKitCore _colorByReducingAlphaInLightAddingWhiteWithAlphaInDark
Color Pressed(const Color& color, Appearance appearance, float less, float white) {
    if (appearance != Appearance::Dark) return {color.r, color.g, color.b, color.a * less};
    const float a = white + color.a * (1.0f - white);
    const auto over = [&](float c) { return a > 0.0f ? (white + c * color.a * (1.0f - white)) / a : 0.0f; };
    return {over(color.r), over(color.g), over(color.b), a};
}

struct PhoneButtonView {
    std::string title;
    std::function<void()> action;
    PhoneButtonOptions options;
    Runtime::State<bool> highlighted = false;
    Runtime::Element body();
};

//@own: a button to a screen reader
void Describe(const Runtime::DrawItem& item, Runtime::AccessibilityNode& node) {
    const auto& d = *static_cast<const PhoneDrawing*>(item.payload.get());
    node.role = d.checked ? Runtime::AccessibilityRole::CheckBox : Runtime::AccessibilityRole::Button, node.enabled = d.enabled;
    node.label = d.label, node.checked = d.checked;
    node.press = Runtime::AccessibilityPress(item);
}

// The symbol before the title and the capsule around them. A toggle that is on is drawn as a prominent one (seam PhoneButtonSelected: a selected
// configuration's colours are not read).
//@re D UIKitCore UIButtonConfiguration
Runtime::Element PhoneButtonView::body() {
    const bool enabled = Runtime::Env<IsEnabledKey>();
    const Appearance appearance = Runtime::Env<AppearanceKey>();
    const double scale = Runtime::Env<DisplayScaleKey>();
    const PhoneButtonMetrics m = PhoneButtonMetricsOf(Runtime::Env<ControlSizeKey>(), !title.empty(), Runtime::Env<DynamicTypeSizeKey>());
    const InteractionState state = !enabled ? InteractionState::Disabled : *highlighted ? InteractionState::Pressed : InteractionState::Idle;
    const auto measure = Runtime::Env<LabelMeasureKey>();
    std::vector<std::string> seams;
    const Size line = measure ? measure->Measure(title.empty() ? "X" : title, m.pointSize, scale, seams) : Size{};
    const Size text = title.empty() ? Size{} : line;
    const Size symbol = measure && options.symbol ? measure->MeasureSymbol(*options.symbol, m.symbolSize, scale, seams).value_or(Size{}) : Size{};
    const double gap = options.symbol && !title.empty() ? GlassButtonLabelIconSpacing : 0.0;
    const Size label{symbol.width + gap + text.width, std::max(line.height, symbol.height)};
    auto drawing = std::make_shared<PhoneDrawing>();
    drawing->enabled = enabled, drawing->label = title.empty() && options.symbol ? SymbolWords(*options.symbol) : title;
    if (options.on) drawing->checked = *options.on ? 1 : 0;
    drawing->append = [=, title = title, name = options.symbol, prominent = options.prominent || options.on.value_or(false)](const PhoneCanvas& canvas) {
        const Rect& f = canvas.frame;
        const PhoneButtonColors colors = PhoneButtonColorsOf(prominent, state, appearance);
        ControlOverlay back{f, std::min(f.width, f.height) * 0.5, colors.fill, 1.0, {}};
        back.continuous = true;
        canvas.parts.push_back(back);
        const double left = f.x + (f.width - label.width) * 0.5, middle = f.y + f.height * 0.5;
        if (name) {
            ControlOverlay part;
            part.frame = {left, middle - symbol.height * 0.5, symbol.width, symbol.height};
            part.symbol = *name, part.pointSize = m.symbolSize, part.color = colors.label;
            canvas.parts.push_back(std::move(part));
        }
        if (!title.empty()) {
            ControlOverlay part;
            part.frame = {left + label.width - text.width, middle - text.height * 0.5, text.width, text.height};
            part.text = title, part.pointSize = m.pointSize, part.color = colors.label;
            canvas.parts.push_back(std::move(part));
        }
        return false;
    };
    Runtime::LeafOptions leaf;
    leaf.kind = PhoneControlKind;
    leaf.sizing = [size = Size{std::max(label.width + 2.0 * m.horizontal, label.height + 2.0 * m.vertical), label.height + 2.0 * m.vertical}, fills = options.fills](const Runtime::ProposedSize& proposal) {
        return Size{fills ? std::max(size.width, proposal.width.value_or(0.0)) : size.width, size.height};
    };
    leaf.explicitAlignment = MiddleLine(measure.get(), m.pointSize, line.height);
    leaf.input = std::make_shared<PressInput>(highlighted, action, enabled, Runtime::InputHandler::FocusShape{{}, (label.height + 2.0 * m.vertical) * 0.5});
    leaf.payload = std::move(drawing);
    leaf.describe = Describe;
    return Runtime::Leaf(std::move(leaf));
}

} // namespace

//@re D UIKitCore UIButtonConfiguration
PhoneButtonMetrics PhoneButtonMetricsOf(ControlSize size, bool titled, DynamicTypeSize type) {
    const auto points = [&](TextStyle style) { return TextStyleSize(style, InterfaceIdiom::Phone, type); };
    switch (size) {
    case ControlSize::Mini: return {points(TextStyle::Subheadline), 10.0, 5.0, points(titled ? TextStyle::Callout : TextStyle::Footnote)};
    case ControlSize::Small: return {points(TextStyle::Subheadline), 10.0, 5.0, points(TextStyle::Callout)};
    case ControlSize::Regular: return {points(TextStyle::Body), 12.0, 7.0, points(TextStyle::Title3)};
    case ControlSize::Large:
    case ControlSize::ExtraLarge: break;
    }
    return {points(TextStyle::Body), 20.0, 15.0, points(titled ? TextStyle::Title3 : TextStyle::Title2)};
}

//@re D UIKitCore +[_UIButtonConfigurationStyleBehaviors grayBehaviors]
PhoneButtonColors PhoneButtonColorsOf(bool prominent, InteractionState state, Appearance appearance) {
    const Color gray = PhoneSystemColor(PhoneColor::SecondarySystemFill, appearance);
    // The label of a filled button is labelColor as a dark appearance has it.
    const Color label = HierarchicalColor(HierarchicalLevel::Primary, prominent ? Appearance::Dark : appearance), fill = prominent ? AccentColor(appearance) : gray;
    if (state == InteractionState::Disabled) return {{gray.r, gray.g, gray.b, gray.a * 0.75f}, HierarchicalColor(HierarchicalLevel::Tertiary, appearance)};
    if (state != InteractionState::Pressed && state != InteractionState::DeeplyPressed) return {fill, label};
    if (prominent) return {Pressed(fill, appearance, 0.75f, 0.2f), {label.r, label.g, label.b, label.a * 0.75f}};
    return {Pressed(fill, appearance, 0.75f, 0.05f), Pressed(label, appearance, 0.75f, 0.1f)};
}

//@own: a bordered button in an iPhone's form
Runtime::Element PhoneButton(std::string title, std::function<void()> action, PhoneButtonOptions options) { return PhoneButtonView{std::move(title), std::move(action), std::move(options)}; }

} // namespace Glassier::Components
