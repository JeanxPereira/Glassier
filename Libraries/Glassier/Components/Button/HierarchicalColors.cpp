#include <Glassier/Components/HierarchicalColors.h>

#include <Glassier/Runtime/Shared.h>
#include <Glassier/Runtime/View.h>

#include <array>
#include <cmath>
#include <cstddef>
#include <utility>

namespace Glassier::Components {

namespace {

// A program's accent. A view whose body asks for the accent runs again when it is another.
//@own: made on first use, and never let go of: a view may still ask as the program ends
const Runtime::Shared<std::optional<ProgramAccent>>& ProgramAccentValue() {
    static const auto* const value = new Runtime::Shared<std::optional<ProgramAccent>>();
    return *value;
}

thread_local std::optional<Color> g_drawn;   // the tint of the leaf being drawn

//@own: Rec. 709 luminance of the decoded sRGB channels (IEC 61966-2-1, public curve)
float LinearLuminance(const Color& color) {
    const auto linear = [](float v) { return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f); };
    return 0.2126f * linear(color.r) + 0.7152f * linear(color.g) + 0.0722f * linear(color.b);
}

} // namespace

//@own: see the header
TintScope::TintScope(const std::optional<Color>& tint) : previous_(std::exchange(g_drawn, tint)) {}
//@own: the one before it again
TintScope::~TintScope() { g_drawn = previous_; }

//@own: AppKit's accent is the system's, a program over Glassier may have its own
void SetProgramAccent(const std::optional<ProgramAccent>& accent) { ProgramAccentValue().Set(accent); }

//@re D SwiftUICore SystemColorType.init(ContentStyle.ID)
std::uint8_t SystemColorTypeOf(HierarchicalLevel level) {
    // LDRB; ADD W9, W9, #0xD (0x190af9184).
    return static_cast<std::uint8_t>(static_cast<std::uint8_t>(level) + 13);
}

//@re D SwiftUICore CoreUIDefaultSystemColorDefinition.value(for:environment:)
Color HierarchicalColor(HierarchicalLevel level, Appearance appearance) {
    // Cases 0xD..0x11 name labelColor .. quinaryLabelColor (name enums 15..19). Their catalog alphas, stored B G R A:
    // LightStandard.car 00 00 00 {d8, 7f, 42, 19, 0c}; DarkStandard.car ff ff ff {d8, 8c, 3f, 19, 0c}.
    static constexpr std::array<int, 5> light{0xd8, 0x7f, 0x42, 0x19, 0x0c};
    static constexpr std::array<int, 5> dark{0xd8, 0x8c, 0x3f, 0x19, 0x0c};
    const std::size_t index = static_cast<std::size_t>(level);
    if (appearance == Appearance::Dark) return Color{1.0f, 1.0f, 1.0f, static_cast<float>(dark[index] / 255.0)};
    return Color{0.0f, 0.0f, 0.0f, static_cast<float>(light[index] / 255.0)};
}

//@re D SwiftUICore CoreUIDefaultSystemColorDefinition.value(for:environment:)
Color SystemFillColor(HierarchicalLevel level, Appearance appearance) {
    // primarySystemFillColor .. quinarySystemFillColor: LightStandard.car 00 00 00 and DarkStandard.car ff ff ff, both {19, 14, 0c, 07, 02}.
    static constexpr std::array<int, 5> alpha{0x19, 0x14, 0x0c, 0x07, 0x02};
    const float a = static_cast<float>(alpha[static_cast<std::size_t>(level)] / 255.0);
    return appearance == Appearance::Dark ? Color{1.0f, 1.0f, 1.0f, a} : Color{0.0f, 0.0f, 0.0f, a};
}

// Element 113's colour fills (re car show), text and image alike: Aqua.car #6096 and #6100, DarkAqua.car #6068 and #6072.
//@re D AppKit _NSCellBorderlessContentStyle
Color BorderlessContentColor(Appearance appearance, bool highlighted) {
    if (appearance == Appearance::Dark) return Color{1.0f, 1.0f, 1.0f, highlighted ? 0.85f : 0.55f};
    return Color{0.0f, 0.0f, 0.0f, highlighted ? 0.85f : 0.5f};
}

//@own: the nearest to the view first
std::optional<Color> ChosenAccent(Appearance appearance) {
    if (g_drawn) return g_drawn;
    if (const std::optional<Color> tint = Runtime::Env<Runtime::TintKey>()) return tint;
    if (const std::optional<ProgramAccent> own = ProgramAccentValue().Get()) return appearance == Appearance::Dark ? own->dark : own->light;
    return std::nullopt;
}

//@re D SwiftUI _colorName
Color AccentColor(Appearance appearance) {
    if (const std::optional<Color> chosen = ChosenAccent(appearance)) return *chosen;
    // The default accent (multicolor, no hardware colour) is named controlAccentBlueColor (0x19b824a58); SystemAppearance's
    // Aqua.car and DarkAqua.car both store ff 7a 00 ff (B G R A).
    return Color{0.0f, static_cast<float>(122.0 / 255.0), 1.0f, 1.0f};
}

//@re D DesignLibrary sub_195F7CA30
Color AutomaticContrast(const Color& tint) {
    return LinearLuminance(tint) > 0.5f ? Color{0.0f, 0.0f, 0.0f, 1.0f} : Color{1.0f, 1.0f, 1.0f, 1.0f};
}

//@re D AppKit +[NSAppearance _isLightTintColor:]
Color LitMenuItemColor(const Color& accent) {
    if (std::pow(LinearLuminance(accent), 1.0f / 2.2f) > 0.75f) return HierarchicalColor(HierarchicalLevel::Primary, Appearance::Light);
    return {1.0f, 1.0f, 1.0f, 1.0f};
}

} // namespace Glassier::Components
