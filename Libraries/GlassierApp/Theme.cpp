#include <GlassierApp/Theme.h>

#include <Glassier/Platform/Preferences.h>

#include <filesystem>

namespace Glassier::App {

namespace {

namespace Prefs = Platform::Preferences;

// The appearance keys of the global domain, as SkyLight writes them (set_appearance_theme_cf_pref 0x182a256f4,
// _SLSSetAppearanceThemeSwitchesAutomatically 0x182a25914: kCFPreferencesAnyApplication, current user, any host).
constexpr const char* kInterfaceStyle = "AppleInterfaceStyle";
constexpr const char* kSwitchesAutomatically = "AppleInterfaceStyleSwitchesAutomatically";

} // namespace

// Automatic is SwitchesAutomatically true (what it resolves to is WindowServer's, not read: here the system's); else Dark is the style
// "Dark"; else Light, both keys absent. A global domain with no file at all was never set up: the system's.
//@re D SkyLight set_appearance_theme_cf_pref
std::optional<Appearance> SavedAppearance() {
    const std::optional<Asset::Value> automatic = Prefs::CopyValue(Prefs::kGlobalDomain, kSwitchesAutomatically);
    if (automatic && automatic->kind == Asset::Value::Kind::Boolean && automatic->boolean) return std::nullopt;
    const std::optional<Asset::Value> style = Prefs::CopyValue(Prefs::kGlobalDomain, kInterfaceStyle);
    if (style && style->kind == Asset::Value::Kind::String && style->text == "Dark") return Appearance::Dark;
    std::error_code ignored;
    if (!std::filesystem::exists(Prefs::DomainFile(Prefs::kGlobalDomain), ignored)) return std::nullopt;
    return Appearance::Light;
}

} // namespace Glassier::App
