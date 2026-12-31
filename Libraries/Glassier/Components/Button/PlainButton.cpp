#include <Glassier/Components/PlainButton.h>

#include <Glassier/Components/Button.h>
#include <Glassier/Components/GlassButtonMetrics.h>
#include <Glassier/Components/PressInput.h>
#include <Glassier/Components/Primitives.h>
#include <Glassier/Components/Text.h>

#include <memory>
#include <utility>

namespace Glassier::Components {

//@re D SwiftUI SwiftUI.PlainButtonStyleBase.makeBody
double PlainButtonOpacity(bool enabled, bool pressed) {
    if (!enabled) return 0.5;
    return pressed ? 0.75 : 1.0;
}

// The label is told it is enabled: the style's own opacity is what dims it, and a Text here would halve itself again.
//@re D SwiftUI SwiftUI.PlainButtonStyleBase.makeBody
Runtime::Element PlainButtonView::body() {
    const bool enabled = Runtime::Env<IsEnabledKey>();
    Runtime::Element shown = Runtime::Element(label).Environment<IsEnabledKey>(true).Opacity(PlainButtonOpacity(enabled, *pressed));
    return std::move(shown)
        .Overlay(Area(std::make_shared<PressInput>(pressed, action, enabled, Runtime::InputHandler::FocusShape{})))
        .Accessibility({.role = Runtime::AccessibilityRole::Button, .enabled = enabled});
}

//@own: Button(action:label:) in the plain style
Runtime::Element PlainButton(Runtime::Element label, std::function<void()> action) {
    return PlainButtonView{std::move(label), std::move(action)};
}

//@re D SwiftUI SwiftUI.TitleAndIconLabelStyle.makeBody
Runtime::Element PlainButtonLabel(std::string title, std::optional<std::string> systemImage) {
    if (!systemImage) return Text(std::move(title));
    Runtime::Element symbol = LevelSymbol(std::move(*systemImage), 13.0, ImageScaleScalars(Runtime::Env<ImageScaleKey>()), HierarchicalLevel::Primary);
    if (title.empty()) return symbol;
    return Runtime::HStack(Runtime::VerticalAlignment::Center, GlassButtonLabelIconSpacing, std::move(symbol), Text(std::move(title)));
}

//@own: the environment's ButtonStyleKey
bool HasPlainButtonStyle() {
    const std::optional<ButtonStyle> style = Runtime::Env<ButtonStyleKey>();
    return style && style->kind == ButtonStyle::Kind::Plain;
}

} // namespace Glassier::Components
