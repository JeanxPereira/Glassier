#include <Glassier/Asset/Strings.h>

#include <Glassier/Asset/Languages.h>
#include <Glassier/Platform/Locale.h>
#include <Glassier/Runtime/View.h>

#include <atomic>
#include <mutex>

namespace Glassier::Asset {

namespace {

// The languages of the program's catalogs.
struct Spoken {
    std::mutex mutex;
    std::vector<std::string> languages;
    std::string development;
};

//@own: made at its first use, which is before main
Spoken& Program() {
    static Spoken& spoken = *new Spoken;
    return spoken;
}

std::atomic<int> forced = -1;   // ForceRightToLeft's, -1 without one

} // namespace

//@own: a catalog's languages with the program's; the first one's own language is the program's
ProgramLanguages::ProgramLanguages(std::span<const std::string_view> languages, std::string_view development) {
    Spoken& program = Program();
    const std::lock_guard lock(program.mutex);
    if (program.development.empty()) program.development = development;
    for (const std::string_view language : languages)
        if (std::ranges::find(program.languages, language) == program.languages.end()) program.languages.emplace_back(language);
}

// The writing direction of the application's language (+[NSParagraphStyle defaultWritingDirectionForLanguage:nil]).
//@re D AppKit +[NSApplication _defaultUserInterfaceLayoutDirection]
bool ProgramRightToLeft() {
    if (const int told = forced; told >= 0) return told != 0;
    Spoken& program = Program();
    const std::lock_guard lock(program.mutex);
    if (std::ranges::none_of(program.languages, [](const std::string& language) { return Platform::RightToLeft(language); })) return false;
    const std::vector<std::string> list = LocalizationsToUse(Platform::UserLanguages(), program.languages);
    return !list.empty() && Platform::RightToLeft(list.front());
}

//@own: kept for ProgramRightToLeft
void ForceRightToLeft(std::optional<bool> rightToLeft) { forced = !rightToLeft ? -1 : *rightToLeft ? 1 : 0; }

//@own: the languages the process was given, none when it follows the person's
LanguagesKey::Value LanguagesKey::DefaultValue() { return Platform::ProcessLanguages(); }

//@own: the bundle's lookup for the running body's languages; a string without arguments is a text, its %% too
std::string LocalizedText(const Bundle& table, std::string_view key, std::span<const FormatArgument> arguments) {
    const std::vector<std::string> languages = Runtime::Env<LanguagesKey>();
    const LocalizedString found = languages.empty() ? table.Localized(key) : table.Localized(key, {}, {}, languages);
    return Format(found, arguments);
}

} // namespace Glassier::Asset
