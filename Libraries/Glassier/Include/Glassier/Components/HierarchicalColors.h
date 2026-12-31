#pragma once

#include <Glassier/Types.h>

#include <cstdint>
#include <optional>

// SwiftUI's hierarchical shape styles (.primary .. .quinary) and Color.accentColor on macOS 27.2.1 (26B131), with no foreground
// style and no background material in the environment: HierarchicalShapeStyle._apply (SwiftUICore 0x190af6f78) takes the system
// colours, OffsetShapeStyle._apply (0x190af7cd0) passes level + 13 as the SystemColorType, and
// CoreUIDefaultSystemColorDefinition.value(for:environment:) (0x19104ec98) names the colour in the DesignLibrary catalog
// (CoreUI's _colorNameStringFromNameEnum:palette:, 0x18f294280): labelColor, secondaryLabelColor, tertiaryLabelColor,
// quaternaryLabelColor, quinaryLabelColor. A fill resolves the same way as a foreground. Read with `re car ... colors` on
// LightStandard.car and DarkStandard.car (DesignLibrary-macOS.bundle, macOSRepositories). Notes: DesignLibrary\GlassButton.md.
//
// Not covered: a foreground style or a background material in the environment (they move the levels off these colours), the
// increased-contrast and faux-vibrant catalogs, and the AppKit selection branch of 0x19104ec98.
namespace Glassier::Components {

// SwiftUI's ContentStyle.ID: the hierarchical level.
enum class HierarchicalLevel : std::uint8_t { Primary = 0, Secondary = 1, Tertiary = 2, Quaternary = 3, Quinary = 4 };

// The SystemColorType a level resolves through: level + 13.
std::uint8_t SystemColorTypeOf(HierarchicalLevel level);

// The level's label colour: black in Aqua, white in DarkAqua, at the catalog's alpha.
Color HierarchicalColor(HierarchicalLevel level, Appearance appearance);

// Color.accentColor: the tint of the view whose body runs or whose leaf is drawn (Element::Tint), else the program's accent, else
// controlAccentBlueColor, RGB 0, 122, 255 in both appearances.
Color AccentColor(Appearance appearance);
// The tint or the program's accent alone; none where the accent is the system's.
std::optional<Color> ChosenAccent(Appearance appearance);
// The accent of the whole program in place of the system's (AccentColor's, so every control's), one for each appearance; none gives the
// system's back. From any thread; the views that asked for the accent are described again.
struct ProgramAccent {
    Color light, dark;
};
void SetProgramAccent(const std::optional<ProgramAccent>& accent);
// What a filled control writes in over its tint: black over a light one (linear luminance above 0.5), else white. The tint's alpha has no part.
Color AutomaticContrast(const Color& tint);
// What a glass menu writes in over its lit row: Aqua's label colour over a light accent (gamma 2.2 grey above 0.75), else white.
Color LitMenuItemColor(const Color& accent);
// While it lives a leaf is drawn on this thread, which is after its view's body has run: its tint (DrawItem's) is the one AccentColor sees.
class TintScope {
public:
    explicit TintScope(const std::optional<Color>& tint);
    ~TintScope();
    TintScope(const TintScope&) = delete;
    TintScope& operator=(const TintScope&) = delete;

private:
    std::optional<Color> previous_;
};
// CoreUI's Borderless effect, a borderless AppKit control's text and template image in a key window: at rest, and highlighted.
Color BorderlessContentColor(Appearance appearance, bool highlighted = false);
// systemFillColor .. quinarySystemFillColor, by the same levels.
Color SystemFillColor(HierarchicalLevel level, Appearance appearance);

} // namespace Glassier::Components
