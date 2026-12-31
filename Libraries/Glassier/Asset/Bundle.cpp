#include <Glassier/Asset/Bundle.h>

#include <Glassier/Asset/Languages.h>
#include <Glassier/Platform/Locale.h>
#include <Glassier/Platform/MappedFile.h>

#include "../Platform/Icu.h"
#include "../Text/Utf8.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace Glassier::Asset {

namespace {

//@own: a property list file read whole; false when it is missing or neither form
bool ReadFile(const std::filesystem::path& path, Value* value, std::string* error) {
    std::error_code ignored;
    if (!std::filesystem::is_regular_file(path, ignored)) return false;
    const std::unique_ptr<Platform::MappedFile> file = Platform::MappedFile::Open(path, error);
    return file != nullptr && ReadPropertyList(file->Bytes(), value, error);
}

//@own: whether a list holds a string
bool Has(const std::vector<std::string>& list, std::string_view item) {
    return std::find(list.begin(), list.end(), item) != list.end();
}

// The matcher over the preferences when there are any; else the development language; else en_US. (A framework that
// may not mix localizations takes the main bundle's list as its preferences; Glassier has no main bundle of Apple's,
// so the user's languages are used, as with mixed localizations allowed.)
//@re D CoreFoundation _CFBundleCopyPreferredLanguagesInList
std::vector<std::string> PreferredLanguages(const std::vector<std::string>& localizations, const std::string& development,
                                            const std::vector<std::string>& preferences) {
    if (!preferences.empty()) return LocalizationsToUse(preferences, localizations);
    if (!development.empty()) return {development};
    return {"en_US"};
}

} // namespace

// A table as the lookup merges it: the .strings-kind entries and the .stringsdict-kind entries, each with the
// position of its language in the search list.
struct Bundle::Table {
    std::vector<std::string> languages;
    const Value* strings = nullptr;
    const Value* plurals = nullptr;
    std::string stringsLanguage, pluralsLanguage;
    std::size_t stringsRank = SIZE_MAX, pluralsRank = SIZE_MAX;
    std::vector<Value> owned;
};

//@own: the tables kept are freed with the bundle
Bundle::~Bundle() = default;

//@re D CoreFoundation _CFBundleCopyBundleLocalizations
std::unique_ptr<Bundle> Bundle::Open(const std::filesystem::path& path, std::string* error) {
    std::error_code ignored;
    std::unique_ptr<Bundle> bundle(new Bundle());
    std::filesystem::path info;
    if (std::filesystem::is_directory(path / "Contents/Resources", ignored)) {
        bundle->resources_ = path / "Contents/Resources";
        info = path / "Contents/Info.plist";
    } else if (std::filesystem::is_directory(path / "Versions/A/Resources", ignored)) {
        bundle->resources_ = path / "Versions/A/Resources";
        info = bundle->resources_ / "Info.plist";
    } else if (std::filesystem::is_directory(path / "Versions/C/Resources", ignored)) {
        // AppKit's and Foundation's version; Versions/Current, which says so, is a link the assets are copied without.
        bundle->resources_ = path / "Versions/C/Resources";
        info = bundle->resources_ / "Info.plist";
    } else if (std::filesystem::is_directory(path / "Resources", ignored)) {
        bundle->resources_ = path / "Resources";
        info = bundle->resources_ / "Info.plist";
    } else if (path.extension() == ".clr" && std::filesystem::is_directory(path, ignored)) {
        // A colour list's bundle keeps its loctable and lproj folders at its top, where -[NSColorList
        // _localizedKeyFromBundleStringFileForKey:]'s +[NSBundle bundleWithPath:] finds them (ColorPickerPalettes26B131.md, section 1).
        bundle->resources_ = path;
        info = path / "Info.plist";
    } else if (std::filesystem::is_regular_file(path / "Info.plist", ignored)) {
        // iOS's and tvOS's: everything at the top.
        bundle->resources_ = path;
        info = path / "Info.plist";
    } else {
        if (error != nullptr) *error = "no resources directory in " + path.string();
        return nullptr;
    }
    Value plist;
    std::string reason;
    if (ReadFile(info, &plist, &reason)) {
        if (const Value* id = plist.Find("CFBundleIdentifier"); id != nullptr && id->kind == Value::Kind::String) bundle->identifier_ = id->text;
        if (const Value* dev = plist.Find("CFBundleDevelopmentRegion"); dev != nullptr && dev->kind == Value::Kind::String) bundle->developmentRegion_ = dev->text;
        // _copyBundleLocalizationsFromResources: CFBundleLocalizations' non-empty strings first.
        if (const Value* list = plist.Find("CFBundleLocalizations"); list != nullptr && list->kind == Value::Kind::Array)
            for (const Value& item : list->items)
                if (item.kind == Value::Kind::String && !item.text.empty()) bundle->localizations_.push_back(item.text);
    }
    // Then every *.lproj directory's name (_CFBundleCopyLProjDirectoriesForURL); CF's directory order is unread, so by name.
    std::vector<std::string> lprojs;
    for (const auto& entry : std::filesystem::directory_iterator(bundle->resources_, ignored)) {
        const std::string name = entry.path().filename().string();
        if (entry.is_directory(ignored) && name.size() > 6 && name.ends_with(".lproj")) lprojs.push_back(name.substr(0, name.size() - 6));
    }
    std::sort(lprojs.begin(), lprojs.end());
    for (const std::string& name : lprojs)
        if (!Has(bundle->localizations_, name)) bundle->localizations_.push_back(name);
    // The development region, unless there by name, with the third character's - and _ swapped, or by its base name
    // (the legacy English/en table is not read).
    const std::string& dev = bundle->developmentRegion_;
    if (!dev.empty()) {
        std::string flipped = dev;
        if (flipped.size() > 2 && (flipped[2] == '-' || flipped[2] == '_')) flipped[2] = flipped[2] == '-' ? '_' : '-';
        const std::string base = Platform::LocaleBaseName(dev);
        bool present = Has(bundle->localizations_, dev) || Has(bundle->localizations_, flipped);
        for (const std::string& name : bundle->localizations_) present = present || (!base.empty() && Platform::LocaleBaseName(name) == base);
        if (!present) bundle->localizations_.push_back(dev);
    }
    return bundle;
}

//@own: see the header
std::unique_ptr<Bundle> Bundle::FromLoctable(std::string_view loctable, std::string developmentRegion) {
    std::unique_ptr<Bundle> bundle(new Bundle());
    bundle->developmentRegion_ = std::move(developmentRegion);
    Value read;
    std::string reason;
    if (ReadPropertyList({reinterpret_cast<const std::uint8_t*>(loctable.data()), loctable.size()}, &read, &reason) && read.kind == Value::Kind::Dictionary) {
        for (const auto& [language, table] : read.entries)
            if (table.kind == Value::Kind::Dictionary) bundle->localizations_.push_back(language);
        bundle->embedded_ = std::move(read);
    } else {
        bundle->seams_.push_back("the program's loctable cannot be read: " + reason);
    }
    return bundle;
}

//@re D CoreFoundation _CFBundleCopyLanguageSearchListInBundle
std::vector<std::string> Bundle::LanguageSearchList(const std::vector<std::string>& user) const {
    std::vector<std::string> list = PreferredLanguages(localizations_, developmentRegion_, user);
    if (list.empty()) list = PreferredLanguages(localizations_, "en_US", user);
    if (list.empty() && !localizations_.empty()) list = PreferredLanguages(localizations_, localizations_.front(), user);
    if (!developmentRegion_.empty()) {
        if (!Has(list, developmentRegion_)) list.push_back(developmentRegion_);
    } else {
        for (const char* fallback : {"en", "English", "en_US"}) {
            if (!Has(localizations_, fallback)) continue;
            if (!Has(list, fallback)) list.push_back(fallback);
            break;
        }
    }
    if (list.empty()) list.push_back("en");
    return list;
}

//@own: a table asked for before is found without the matcher
const Bundle::Table& Bundle::Find(const std::string& name, const std::vector<std::string>& user) const {
    std::vector<std::string> asked{name};
    asked.insert(asked.end(), user.begin(), user.end());
    if (const auto it = found_.find(asked); it != found_.end()) return *it->second;
    const Table& table = Load(name, user);
    found_.emplace(std::move(asked), &table);
    return table;
}

//@re D CoreFoundation _CFBundleGetStringsSources
const Bundle::Table& Bundle::Load(const std::string& name, const std::vector<std::string>& user) const {
    std::vector<std::string> languages = LanguageSearchList(user);
    languages.push_back("Base");
    languages.push_back("");
    std::string cacheKey = name;
    for (const std::string& language : languages) cacheKey += "\n" + language;
    if (const auto it = tables_.find(cacheKey); it != tables_.end()) return *it->second;

    auto table = std::make_unique<Table>();
    table->languages = languages;
    table->owned.reserve(3);
    std::string reason;

    if (embedded_) {
        for (std::size_t i = 0; i < languages.size() && table->strings == nullptr && name == "Localizable"; ++i)
            if (const Value* const entries = embedded_->Find(languages[i]); entries != nullptr && entries->kind == Value::Kind::Dictionary)
                table->strings = table->plurals = entries, table->stringsLanguage = table->pluralsLanguage = languages[i], table->stringsRank = table->pluralsRank = i;
        return *tables_.emplace(cacheKey, std::move(table)).first->second;
    }

    // The files: the first language with a .strings or .stringsdict fixes both (the empty language is the root).
    std::size_t fileRank = SIZE_MAX;
    std::optional<std::size_t> stringsFile, pluralsFile;
    for (std::size_t i = 0; i < languages.size() && fileRank == SIZE_MAX; ++i) {
        const std::filesystem::path directory = languages[i].empty() ? resources_ : resources_ / (languages[i] + ".lproj");
        for (const bool plural : {false, true}) {
            const std::filesystem::path file = directory / (name + (plural ? ".stringsdict" : ".strings"));
            Value read;
            std::error_code ignored;
            if (!std::filesystem::is_regular_file(file, ignored)) continue;
            if (!ReadFile(file, &read, &reason) || read.kind != Value::Kind::Dictionary) {
                // An old-style text .strings (the parser's strings-file mode) is not ported.
                seams_.push_back("NOT VERIFIED: " + file.string() + " is not a property list this reader takes (" + reason + ")");
                continue;
            }
            fileRank = i;
            table->owned.push_back(std::move(read));
            (plural ? pluralsFile : stringsFile) = table->owned.size() - 1;
        }
    }

    // The loctable: a top-level key per language; LocProvenance:<language> bit 0 the strings kind, bit 1 the
    // stringsdict kind (both when the number is missing).
    std::optional<std::size_t> locStrings, locPlurals;
    std::size_t locStringsRank = SIZE_MAX, locPluralsRank = SIZE_MAX;
    const std::filesystem::path loctable = resources_ / (name + ".loctable");
    std::error_code ignored;
    if (std::filesystem::is_regular_file(loctable, ignored)) {
        const std::unique_ptr<Platform::MappedFile> file = Platform::MappedFile::Open(loctable, &reason);
        const PropertyList list(file != nullptr ? file->Bytes() : std::span<const std::uint8_t>());
        std::vector<std::pair<std::uint64_t, std::uint64_t>> top;
        if (file == nullptr || !list.Valid() || !list.Dictionary(list.Top(), &top, &reason)) {
            seams_.push_back("loctable failed to load: " + loctable.string() + ": " + reason);
        } else {
            std::map<std::string, std::uint64_t> keys;
            for (const auto& [k, v] : top) {
                std::string key;
                if (list.Text(k, &key, &reason)) keys[key] = v;
            }
            Value provenance;
            if (const auto it = keys.find("LocProvenance"); it != keys.end()) ReadValue(list, it->second, &provenance, &reason);
            for (std::size_t i = 0; i < languages.size(); ++i) {
                const std::string& language = languages[i];
                const auto it = keys.find(language);
                if (language.empty() || it == keys.end() || language == "LocProvenance") continue;
                // _CFBundleCopyMostAppropriateLocTableDeviceAndPlatformSpecificVariants: its scoring is unread.
                for (const char* suffix : {"~", "-macos"})
                    for (const auto& [key, unused] : keys)
                        if (key.starts_with(language + suffix)) seams_.push_back("NOT VERIFIED: " + loctable.string() + " has the variant " + key + "; the plain language is taken");
                std::int64_t bits = 3;
                if (const Value* number = provenance.Find(language); number != nullptr && number->kind == Value::Kind::Integer) bits = number->integer;
                const bool forStrings = (bits & 1) != 0 && !locStrings, forPlurals = (bits & 2) != 0 && !locPlurals;
                if (!forStrings && !forPlurals) continue;
                Value entries;
                if (!ReadValue(list, it->second, &entries, &reason) || entries.kind != Value::Kind::Dictionary) continue;
                table->owned.push_back(std::move(entries));
                if (forStrings) locStrings = table->owned.size() - 1, locStringsRank = i;
                if (forPlurals) locPlurals = table->owned.size() - 1, locPluralsRank = i;
                if (locStrings && locPlurals) break;
            }
        }
    }

    // A file beats the loctable unless the loctable's language comes first (an installed file of the same language overrides it).
    const auto choose = [&](std::optional<std::size_t> fromFile, std::optional<std::size_t> fromLoc, std::size_t locRank,
                            const Value** out, std::string* language, std::size_t* rank) {
        if (fromFile && fileRank <= locRank) {
            *out = &table->owned[*fromFile], *rank = fileRank;
        } else if (fromLoc) {
            *out = &table->owned[*fromLoc], *rank = locRank;
        } else {
            return;
        }
        *language = languages[*rank];
    };
    choose(stringsFile, locStrings, locStringsRank, &table->strings, &table->stringsLanguage, &table->stringsRank);
    choose(pluralsFile, locPlurals, locPluralsRank, &table->plurals, &table->pluralsLanguage, &table->pluralsRank);
    return *tables_.emplace(cacheKey, std::move(table)).first->second;
}

//@re D CoreFoundation CFBundleCopyLocalizedString
LocalizedString Bundle::Localized(std::string_view key, std::string_view value, std::string_view table) const {
    return Localized(key, value, table, Platform::UserLanguages());
}

//@re D CoreFoundation _CFBundleCopyLocalizedStringForLocalizationTableURLAndMarkdownOption
LocalizedString Bundle::Localized(std::string_view key, std::string_view value, std::string_view tableName,
                                  const std::vector<std::string>& user) const {
    if (key.empty()) return {std::string(value), std::nullopt, {}};
    const std::lock_guard lock(mutex_);
    const Table& table = Find(tableName.empty() ? std::string("Localizable") : std::string(tableName), user);
    // The .strings entries win only when their language comes before the stringsdict's.
    const bool stringsFirst = table.stringsRank < table.pluralsRank;
    const Value* found = nullptr;
    std::string language;
    for (int pass = 0; pass < 2 && found == nullptr; ++pass) {
        const bool strings = (pass == 0) == stringsFirst;
        const Value* source = strings ? table.strings : table.plurals;
        if (source != nullptr) found = source->Find(key), language = strings ? table.stringsLanguage : table.pluralsLanguage;
    }
    if (found == nullptr) return {value.empty() ? std::string(key) : std::string(value), std::nullopt, {}};

    LocalizedString result;
    result.localization = language;
    Value entry = *found;
    // _postProcessStringsDict: the device-specific rule (mac, then other) replaces the entry; the format key wraps it.
    if (entry.kind == Value::Kind::Dictionary) {
        if (const Value* device = entry.Find("NSStringDeviceSpecificRuleType"); device != nullptr && device->kind == Value::Kind::Dictionary) {
            const Value* chosen = device->Find("mac");
            if (chosen == nullptr) chosen = device->Find("other");
            if (chosen != nullptr) entry = Value(*chosen);
        }
    }
    if (entry.kind == Value::Kind::String) {
        result.text = entry.text;
    } else if (entry.kind == Value::Kind::Dictionary) {
        if (entry.Find("NSStringVariableWidthRuleType") != nullptr)
            seams_.push_back("NOT VERIFIED: " + std::string(key) + " has a variable-width rule (_CFStringCreateWithWidthContexts is unread)");
        const Value* format = entry.Find("NSStringLocalizedFormatKey");
        result.text = format != nullptr && format->kind == Value::Kind::String ? format->text : std::string(key);
        result.configuration = std::move(entry);
    } else {
        result.text = std::string(key);
    }
    // Markdown with inflection (_CFStringCreateByParsingMarkdownAndInflectingIfNeeded) runs only for com.apple. bundles
    // on a string with ^[; the inflection is not ported: the words stay as they are written, without the marks.
    if (identifier_.find("com.apple.") != std::string::npos)
        for (std::size_t at = result.text.find("^["); at != std::string::npos; at = result.text.find("^[", at)) {
            const std::size_t middle = result.text.find("](", at), close = middle == std::string::npos ? middle : result.text.find(')', middle);
            if (close == std::string::npos) break;
            seams_.push_back("NOT VERIFIED: " + std::string(key) + " holds inflection markdown: its words are not inflected");
            result.text.erase(middle, close + 1 - middle), result.text.erase(at, 2);
        }
    return result;
}

//@own: the seams met so far
std::vector<std::string> Bundle::Seams() const {
    const std::lock_guard lock(mutex_);
    return seams_;
}

//@re D CoreFoundation _CFCopyResolvedFormatStringWithConfiguration
const std::string* ResolvedFormat(const Value& variable, const FormatArgument& argument, std::string_view locale) {
    const Value* type = variable.Find("NSStringFormatSpecTypeKey");
    if (type == nullptr || type->text != "NSStringPluralRuleType") return nullptr;
    if (std::holds_alternative<std::string>(argument)) return nullptr;
    const bool integer = std::holds_alternative<std::int64_t>(argument);
    const double number = integer ? double(std::get<std::int64_t>(argument)) : std::get<double>(argument);
    const auto text = [&](std::string_view category) -> const std::string* {
        const Value* found = variable.Find(category);
        return found != nullptr && found->kind == Value::Kind::String ? &found->text : nullptr;
    };
    if (integer && std::get<std::int64_t>(argument) == 0)
        if (const std::string* zero = text("zero")) return zero;
    if (integer && std::get<std::int64_t>(argument) == INT64_MAX) return text("other");
    const std::string category = Platform::PluralCategory(locale.empty() ? std::string_view("en") : locale, number);
    if (const std::string* chosen = text(category)) return chosen;
    if (integer && std::get<std::int64_t>(argument) == 1)
        if (const std::string* one = text("one")) return one;
    return text("other");
}

namespace {

//@own: whether every character of a text answers
template <class Is>
bool Every(std::string_view text, const Is& is) {
    for (std::size_t at = 0; at < text.size();)
        if (!is(static_cast<UChar32>(Text::NextCharacter(text, at)))) return false;
    return true;
}

//@own: a character's script, ICU's
UScriptCode ScriptOf(UChar32 c) {
    UErrorCode status = U_ZERO_ERROR;
    return uscript_getScript(c, &status);
}

// The format a technical term, %[tt]@, takes in a language: its own rules, read from the constant at 0x1E241B040. Finnish leaves a space after one
// with a space inside for the case that follows, Thai sets off by a space the side whose letter is not Thai, Chinese and Japanese quote what is not
// in Latin letters.
//@re D CoreFoundation _CFCopyResolvedFormatStringWithConfiguration
std::string TechnicalTermFormat(const std::string& term, std::string_view locale) {
    const std::vector<std::string> best = LocalizationsToUse({std::string(locale)}, {"en", "fi", "ja", "th", "zh-Hans", "zh-Hant"});
    const std::string language = best.empty() ? std::string() : best.front();
    if (term.empty()) return "%@";
    if (language == "fi") return Every(term, [](UChar32 c) { return u_isblank(c) == 0; }) ? "%@" : "%@ ";
    if (language == "th") {
        std::size_t last = term.size() - 1, first = 0;
        while (last > 0 && (static_cast<unsigned char>(term[last]) & 0xC0) == 0x80) --last;
        const bool starts = ScriptOf(static_cast<UChar32>(Text::NextCharacter(term, first))) == USCRIPT_THAI;
        const bool ends = ScriptOf(static_cast<UChar32>(Text::NextCharacter(term, last))) == USCRIPT_THAI;
        return std::string(starts ? "" : " ") + "%@" + (ends ? "" : " ");
    }
    if (language != "ja" && !language.starts_with("zh")) return "%@";
    if (Every(term, [](UChar32 c) { return c == ' ' || ScriptOf(c) == USCRIPT_LATIN; })) return "%@";
    return language == "zh-Hant" ? "\u300C%@\u300D" : "\u201C%@\u201D";
}

// By ICU's directions; the older path's bitmap (102 of CFUniChar) is taken to hold the same letters and digits.
//@re D CoreFoundation _CFStringHasStrongOrWeakRTL
bool HasRightToLeft(std::string_view text) {
    return !Every(text, [](UChar32 c) {
        const UCharDirection way = u_charDirection(c);
        return way != U_RIGHT_TO_LEFT && way != U_RIGHT_TO_LEFT_ARABIC && way != U_ARABIC_NUMBER;
    });
}

//@re D CoreFoundation __CFStringAppendFormatCore
void AppendFormat(std::string& out, std::string_view format, const Value* configuration, std::span<const FormatArgument> arguments,
                  std::size_t& next, std::string_view locale, int depth) {
    // Whether an object is kept from turning what is around it, and from where what was written is looked at for it.
    bool isolating = false;
    std::size_t looked = 0;
    for (std::size_t i = 0; i < format.size(); ++i) {
        if (format[i] != '%') {
            out += format[i];
            continue;
        }
        const std::size_t start = i++;
        if (i < format.size() && format[i] == '%') {
            out += '%';
            continue;
        }
        // n$
        std::size_t index = next, digits = i;
        while (digits < format.size() && format[digits] >= '0' && format[digits] <= '9') ++digits;
        bool positional = false;
        if (digits > i && digits < format.size() && format[digits] == '$') {
            index = static_cast<std::size_t>(std::stoul(std::string(format.substr(i, digits - i)))) - 1;
            positional = true;
            i = digits + 1;
        }
        // %#@name@
        if (i + 1 < format.size() && format[i] == '#' && format[i + 1] == '@') {
            const std::size_t close = format.find('@', i + 2);
            const std::string name(format.substr(i + 2, close == std::string_view::npos ? 0 : close - i - 2));
            const Value* variable = configuration != nullptr ? configuration->Find(name) : nullptr;
            const std::string* chosen = variable != nullptr && index < arguments.size() && depth < 10
                                            ? ResolvedFormat(*variable, arguments[index], locale) : nullptr;
            if (close == std::string_view::npos || chosen == nullptr) {
                out += format.substr(start, close == std::string_view::npos ? std::string_view::npos : close + 1 - start);
                if (close == std::string_view::npos) return;
                i = close;
                continue;
            }
            // The chosen string is formatted with the same arguments from the same index.
            std::size_t inner = index;
            AppendFormat(out, *chosen, configuration, arguments, inner, locale, depth + 1);
            if (!positional) next = std::max(next, inner);
            i = close;
            continue;
        }
        // [rule] before the conversion; a rule that is not known changes nothing.
        std::string_view rule;
        if (format[i < format.size() ? i : start] == '[')
            if (const std::size_t close = format.find(']', i); close != std::string_view::npos) rule = format.substr(i + 1, close - i - 1), i = close + 1;
        // Flags, width, precision and length, then the conversion.
        std::string spec = "%";
        while (i < format.size() && std::string_view("-+ #0123456789.").find(format[i]) != std::string_view::npos) spec += format[i++];
        while (i < format.size() && std::string_view("hlqzjtL").find(format[i]) != std::string_view::npos) ++i;
        if (i >= format.size()) {
            out += format.substr(start);
            return;
        }
        const char conversion = format[i];
        if (index >= arguments.size()) {
            out += format.substr(start, i + 1 - start);
            continue;
        }
        const FormatArgument& argument = arguments[index];
        if (!positional) next = index + 1;
        char text[128];
        if (conversion == '@') {
            const auto* const s = std::get_if<std::string>(&argument);
            if (s == nullptr) continue;
            if (rule == "tt" && depth < 10) {
                std::size_t inner = 0;
                AppendFormat(out, TechnicalTermFormat(*s, locale), nullptr, {&argument, 1}, inner, locale, depth + 1);
                continue;
            }
            // __CFShouldUseIsolatesForAppendingValue: a value written from right to left, or put after text that is, or, at the start, before it.
            isolating = isolating || HasRightToLeft(*s) || HasRightToLeft(out.empty() ? format.substr(i + 1) : std::string_view(out).substr(looked));
            out += isolating ? "\u2068" + *s + "\u2069" : *s;
            if (!isolating) looked = out.size();
        } else if (conversion == 'd' || conversion == 'i' || conversion == 'u' || conversion == 'x' || conversion == 'X' || conversion == 'o') {
            const long long value = std::holds_alternative<std::int64_t>(argument) ? std::get<std::int64_t>(argument)
                                  : std::holds_alternative<double>(argument) ? static_cast<long long>(std::get<double>(argument)) : 0;
            std::snprintf(text, sizeof text, (spec + "ll" + conversion).c_str(), value);
            out += text;
        } else if (std::string_view("fFeEgGaA").find(conversion) != std::string_view::npos) {
            const double value = std::holds_alternative<double>(argument) ? std::get<double>(argument)
                               : std::holds_alternative<std::int64_t>(argument) ? double(std::get<std::int64_t>(argument)) : 0.0;
            std::snprintf(text, sizeof text, (spec + conversion).c_str(), value);
            out += text;
        } else {
            out += format.substr(start, i + 1 - start);
        }
    }
}

} // namespace

//@re D CoreFoundation __CFStringAppendFormatCore
std::string Format(const LocalizedString& format, std::span<const FormatArgument> arguments, std::string_view locale) {
    const std::string user = locale.empty() ? Platform::UserLocale() : std::string(locale);
    // NSStringFormatLocaleKey overrides the locale the call passes.
    std::string chosen = user;
    if (format.configuration)
        if (const Value* key = format.configuration->Find("NSStringFormatLocaleKey"); key != nullptr && key->kind == Value::Kind::String) chosen = key->text;
    std::string out;
    std::size_t next = 0;
    AppendFormat(out, format.text, format.configuration ? &*format.configuration : nullptr, arguments, next, chosen, 0);
    return out;
}

} // namespace Glassier::Asset
