#include <Glassier/Components/Button.h>

#include <Glassier/Components/Font.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace Glassier::Components {

//@own: SwiftUI's Glass.regular as a value
Glass Glass::Regular() {
    return Glass{};
}

//@own: SwiftUI's Glass.clear as a value
Glass Glass::Clear() {
    Glass glass;
    glass.variant = Variant::Clear;
    return glass;
}

//@own: SwiftUI's Glass.identity as a value
Glass Glass::Identity() {
    Glass glass;
    glass.variant = Variant::Identity;
    return glass;
}

//@own: SwiftUI's Glass.tint(_:) as a value
Glass Glass::Tint(std::optional<Color> color) const {
    Glass glass = *this;
    glass.tint = color;
    return glass;
}

//@own: SwiftUI's Glass.interactive(_:) as a value
Glass Glass::Interactive(bool interactive) const {
    Glass glass = *this;
    glass.isInteractive = interactive;
    return glass;
}

//@own: value equality, the tint compared component by component
bool Glass::operator==(const Glass& other) const {
    if (variant != other.variant || isInteractive != other.isInteractive || tint.has_value() != other.tint.has_value()) return false;
    return !tint || (tint->r == other.tint->r && tint->g == other.tint->g && tint->b == other.tint->b && tint->a == other.tint->a);
}

//@own: `.glass`
ButtonStyle ButtonStyle::GlassStyle() {
    return ButtonStyle{};
}

//@own: `.glass(Glass)`
ButtonStyle ButtonStyle::GlassStyle(Components::Glass glass) {
    ButtonStyle style;
    style.glass = glass;
    return style;
}

//@own: `.glassProminent`
ButtonStyle ButtonStyle::GlassProminent() {
    ButtonStyle style;
    style.kind = Kind::GlassProminent;
    return style;
}

//@own: `.plain`
ButtonStyle ButtonStyle::Plain() {
    ButtonStyle style;
    style.kind = Kind::Plain;
    return style;
}

//@own: `.bordered`
ButtonStyle ButtonStyle::Bordered() {
    ButtonStyle style;
    style.kind = Kind::Bordered;
    return style;
}

//@own: `.borderedProminent`
ButtonStyle ButtonStyle::BorderedProminent() {
    ButtonStyle style;
    style.kind = Kind::BorderedProminent;
    return style;
}

//@own: `.accessoryBar`
ButtonStyle ButtonStyle::AccessoryBar() {
    ButtonStyle style;
    style.kind = Kind::AccessoryBar;
    return style;
}

//@own: `.accessoryBarAction`
ButtonStyle ButtonStyle::AccessoryBarAction() {
    ButtonStyle style;
    style.kind = Kind::AccessoryBarAction;
    return style;
}

//@own: the styles after `.plain`
bool ButtonStyle::Pushes() const { return kind >= Kind::Bordered; }

// Over an emphasized selection, light or dark: white, the Selection Image of the appearance's catalog, at the opacity of the level.
//@re D SwiftUICore CoreUIDefaultSystemColorDefinition.value(for:environment:)
Color LevelColor(HierarchicalLevel level) {
    static constexpr std::array<float, 5> kSelected{1.0f, 0.7f, 0.35f, 0.2f, 0.1f};
    if (const ForegroundStyles styles = Runtime::Env<ForegroundStylesKey>(); styles.count > 0 || styles.offset > 0) {
        static constexpr std::array<float, 5> kLevels{1.0f, 0.5f, 0.25f, 0.18f, 0.18f};
        const std::size_t asked = std::min<std::size_t>(static_cast<std::size_t>(level) + styles.offset, kLevels.size() - 1);
        if (styles.count > 1) return styles.colors.at(std::min<std::size_t>(asked, styles.count - 1u));
        if (styles.count == 1) {
            Color color = styles.colors[0];
            color.a *= kLevels.at(asked);
            return color;
        }
        level = static_cast<HierarchicalLevel>(asked);
    }
    if (Runtime::Env<BackgroundProminenceKey>() == BackgroundProminence::Increased) return {1.0f, 1.0f, 1.0f, kSelected.at(static_cast<std::size_t>(level))};
    return HierarchicalColor(level, Runtime::Env<AppearanceKey>());
}

//@own: no style set is SwiftUI's automatic style, which is not ported: a button without a glass style draws nothing
ButtonStyleKey::Value ButtonStyleKey::DefaultValue() {
    return std::nullopt;
}

//@re D SwiftUICore EnvironmentValues.controlSize.getter
ControlSizeKey::Value ControlSizeKey::DefaultValue() {
    // ControlSizeKey.defaultValue is nil (5); the getter gives .regular (2) for nil.
    return ControlSize::Regular;
}

//@own: the host sets the appearance; light until it does
AppearanceKey::Value AppearanceKey::DefaultValue() {
    return Appearance::Light;
}

//@own: the host sets the display scale; 1 until it does
DisplayScaleKey::Value DisplayScaleKey::DefaultValue() {
    return 1.0;
}

//@own: the host hands the measure; without one a label measures zero and the seam "LabelMeasure" is recorded
LabelMeasureKey::Value LabelMeasureKey::DefaultValue() {
    return nullptr;
}

//@re D DesignLibrary DesignLibrary_extension_anon_Key_controlContext_defaultValue_getter
ControlContextKey::Value ControlContextKey::DefaultValue() {
    return 0; // the empty OptionSet
}

//@own: at once where nothing is said
ContentTransitionKey::Value ContentTransitionKey::DefaultValue() {
    return ContentTransition::Identity;
}

//@own: a label's symbol is medium unless imageScale says otherwise
ImageScaleKey::Value ImageScaleKey::DefaultValue() {
    return ImageScale::Medium;
}

//@re D CoreUI +[CUIVectorGlyphMutator _interpolationData]
Symbol::GlyphScalars ImageScaleScalars(ImageScale scale) {
    return scale == ImageScale::Large ? Symbol::LargeRegularScalars : scale == ImageScale::Small ? Symbol::SmallRegularScalars : Symbol::MediumRegularScalars;
}

//@own: no toolbar group above a view until ToolbarGroup sets one
ToolbarGroupKey::Value ToolbarGroupKey::DefaultValue() {
    return nullptr;
}

//@own: Button(title, action) as a Runtime element
Runtime::Element Button(std::string title, InteractionState interaction) {
    return Runtime::Element(GlassButtonView{std::move(title), std::nullopt, interaction});
}

//@own: Button(title, systemImage:, action) as a Runtime element
Runtime::Element Button(std::string title, std::string systemImage, InteractionState interaction) {
    return Runtime::Element(GlassButtonView{std::move(title), std::move(systemImage), interaction});
}

//@re D DesignLibrary DesignLibrary.MacGlassButton.body_getter
bool GlassButtonContains(BorderShape shape, Size size, Point point, ControlSize controlSize) {
    // contentShape(borderShape): the hit area is the border shape's path. The continuous corner's curve is not read (seam
    // ContinuousCorner): a corner is taken as a circular arc of the shape's radius.
    const Rect frame = BorderShapeFrame(shape, Rect{0.0, 0.0, size.width, size.height});
    if (point.x < frame.x || point.y < frame.y || point.x > frame.x + frame.width || point.y > frame.y + frame.height) return false;
    const double radius = std::min(BorderShapeCornerRadius(shape, controlSize, frame), std::min(frame.width, frame.height) / 2.0);
    const double dx = std::max(std::abs(point.x - (frame.x + frame.width / 2.0)) - (frame.width / 2.0 - radius), 0.0);
    const double dy = std::max(std::abs(point.y - (frame.y + frame.height / 2.0)) - (frame.height / 2.0 - radius), 0.0);
    return dx * dx + dy * dy <= radius * radius;
}

//@own: the host's side of the button gesture: hover by the border shape, the press by SwiftUI's gesture (ButtonGesture.h)
bool ButtonTracker::Handle(Event event, Point point, BorderShape shape, Size size, ControlSize controlSize, ButtonPointerKind pointer) {
    if (event == Event::Leave) {
        inside_ = false;
        gesture_.Cancel();
        return false;
    }
    inside_ = GlassButtonContains(shape, size, point, controlSize);
    if (!enabled_) return false;
    // The event reaches the gesture where the content shape is hit; once a press is held, its events follow the gesture's bounds.
    if (event == Event::Down && inside_ && !gesture_.Held()) gesture_.Active(point, size, pointer);
    else if (event == Event::Move && gesture_.Held()) gesture_.Active(point, size, pointer);
    else if (event == Event::Up && gesture_.Held()) return gesture_.End(point, size, pointer).action;
    return false;
}

//@own: disabling cancels a held press
void ButtonTracker::SetEnabled(bool enabled) {
    enabled_ = enabled;
    if (!enabled) gesture_.Cancel();
}

//@own: pressed while the gesture's phase is 2, else hovered, else idle
InteractionState ButtonTracker::State() const {
    if (!enabled_) return InteractionState::Disabled;
    if (gesture_.Pressed()) return InteractionState::Pressed;
    if (inside_) return InteractionState::Rollover;
    return InteractionState::Idle;
}

} // namespace Glassier::Components
