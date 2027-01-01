#include <GlassierApp/App.h>
#include <GlassierApp/Theme.h>

#include "Inspector.h"

#include <Glassier/Asset/Strings.h>
#include <Glassier/Platform/Clipboard.h>
#include <Glassier/Platform/Locale.h>

#include <Glassier/Text/Emoji.h>
#include <Glassier/Text/FontCascade.h>

#include <algorithm>
#include <cstdlib>
#include <system_error>

namespace Glassier::App {

std::filesystem::path FindAssets(std::filesystem::path start) {
    std::error_code ignored;
    while (!start.empty()) {
        // Many programs have a folder of this name: Apple's files are in the one that has their System.
        const std::filesystem::path candidate = start / "Assets";
        if (std::filesystem::is_directory(candidate / "System/Library", ignored)) return candidate;
        const std::filesystem::path parent = start.parent_path();
        if (parent == start) break;
        start = parent;
    }
    return {};
}

std::shared_ptr<const Components::Clipboard> SystemClipboard() {
    static const auto clipboard = std::make_shared<const Components::Clipboard>(
        Components::Clipboard{[] { return Platform::ClipboardText(); }, [](const std::string& text) { return Platform::SetClipboardText(text); }, Platform::ClipboardImage, Platform::SetClipboardImage});
    return clipboard;
}

std::filesystem::path FindAssets() {
    if (const char* chosen = std::getenv("GLASSIER_ASSETS"); chosen != nullptr && chosen[0] != 0) return std::filesystem::path(chosen);
    const std::filesystem::path beside = FindAssets(ExecutableFolder());
    if (!beside.empty()) return beside;
    if (const std::filesystem::path above = FindAssets(std::filesystem::current_path()); !above.empty()) return above;
    // A program built into a folder of its own, outside the repository it was built from.
    const std::filesystem::path built = GLASSIER_ASSETS_HINT;
    std::error_code ignored;
    if (std::filesystem::is_directory(built, ignored)) return built;
    // The copy the installed programs read.
    const std::filesystem::path data = DataFolder();
    const std::filesystem::path installed = data / "Assets";
    return !data.empty() && std::filesystem::is_directory(installed, ignored) ? installed : std::filesystem::path();
}

void UseSystemText(const std::filesystem::path& assets) {
    using Text::CascadeFont;
    std::error_code ignored;
    const std::filesystem::path fonts = assets / "System/Library/Fonts";
    std::vector<Text::FontCascade::File> files;
    // The same fonts at macOS's place and at tvOS's.
    const auto add = [&](CascadeFont font, std::initializer_list<std::filesystem::path> places) {
        const auto there = std::ranges::find_if(places, [&](const auto& place) { return std::filesystem::is_regular_file(place, ignored); });
        if (there != places.end()) files.push_back({font, *there});
    };
    const auto both = [&](CascadeFont font, const char* name) { add(font, {fonts / name, assets / "tvOS/System/Library/Fonts/Core" / name}); };
    // Named here without being asked of Apple's server: the recipe of a program holds only what the program itself marks.
    const std::filesystem::path chinese = assets / "System/Library/PrivateFrameworks/FontServices.framework/Versions/A/Resources/Reserved/PingFangUI.ttc";
    for (const CascadeFont font : {CascadeFont::SimplifiedChinese, CascadeFont::TraditionalChinese, CascadeFont::HongKongChinese, CascadeFont::MacaoChinese}) add(font, {chinese});
    both(CascadeFont::Japanese, "HiraginoKakuGothic.ttc");
    both(CascadeFont::Korean, "AppleSDGothicNeo.ttc");
    both(CascadeFont::Arabic, "SFArabic.ttf");
    both(CascadeFont::Hebrew, "SFHebrew.ttf");
    both(CascadeFont::Thai, "ThonburiUI.ttc");
    both(CascadeFont::Devanagari, "SFIndia.ttc");
    Text::UseScripts(std::move(files));
    if (const std::filesystem::path emoji = fonts / "Apple Color Emoji.ttc"; std::filesystem::is_regular_file(emoji, ignored)) Text::UseEmoji(emoji);
}

bool Arguments::Has(std::string_view name) const { return std::ranges::find(words_, name) != words_.end(); }

std::optional<std::string> Arguments::Value(std::string_view name) const {
    const auto at = std::ranges::find(words_, name);
    return at == words_.end() || at + 1 == words_.end() ? std::nullopt : std::optional(*(at + 1));
}

// --dark and --light for this run, else the saved choice (Light or Dark), else the system's.
Appearance Arguments::Theme() const {
    return Has("--dark") ? Appearance::Dark : Has("--light") ? Appearance::Light : SavedAppearance().value_or(SystemAppearance());
}

void Arguments::UseInspector() const {
    const char* const asked = std::getenv("GLASSIER_INSPECT");
    if (Has("--inspect") || (asked != nullptr && asked[0] != 0)) ViewInspector::Enable(Has("--inspect"));
}

void Arguments::UseLanguage() const {
    if (const std::optional<std::string> language = Value("--language")) Platform::SetProcessLanguages({*language}, Platform::LocaleBaseName(*language));
    if (Has("--right-to-left")) Asset::ForceRightToLeft(true);
}

bool Arguments::ReduceMotion() const { return Has("--reduce-motion") || SystemReduceMotion(); }

std::optional<Platform::Shortcut> ParseShortcut(std::string_view text) {
    Platform::Shortcut shortcut;
    for (bool last = false; !last;) {
        const std::size_t plus = text.find('+');
        last = plus == std::string_view::npos;
        std::string word;
        for (const char c : text.substr(0, plus)) word += c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
        if (!last) text.remove_prefix(plus + 1);
        if (!last && word == "alt") shortcut.modifiers.option = true;
        else if (!last && word == "ctrl") shortcut.modifiers.control = true;
        else if (!last && word == "shift") shortcut.modifiers.shift = true;
        else if (last && word == "space") shortcut.key = ' ';
        else if (last && word.size() == 1 && word[0] >= 'a' && word[0] <= 'z') shortcut.key = static_cast<char>(word[0] - 'a' + 'A');
        else if (last && word.size() == 1 && word[0] >= '0' && word[0] <= '9') shortcut.key = word[0];
        else return std::nullopt;
    }
    const Runtime::KeyModifiers& held = shortcut.modifiers;
    if (!held.option && !held.control && !held.shift) return std::nullopt;
    return shortcut;
}

} // namespace Glassier::App
