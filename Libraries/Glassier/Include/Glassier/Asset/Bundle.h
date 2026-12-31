#pragma once

#include <Glassier/Asset/PropertyList.h>

#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

// A bundle's localized strings as CoreFoundation looks them up (CFBundleCopyLocalizedString's C path, the live one in
// 26B131): Notes\CoreFoundation\LocalizedStrings26B131.md.
namespace Glassier::Asset {

// One argument of a localized format: an integer, a real or a string (%@).
using FormatArgument = std::variant<std::int64_t, double, std::string>;

// A table's answer: a string, or a plural entry's format with the entry that configures its %#@name@ variables.
struct LocalizedString {
    std::string text;
    std::optional<Value> configuration;
    std::string localization;   // the language the table came from; empty when the key was missing
};

class Bundle {
public:
    // A bundle directory: an app (Contents/Info.plist, Contents/Resources), a framework (Versions/A/Resources, its
    // Info.plist inside) or a plain bundle (Resources). Nothing (and *error set) when it has no resources directory.
    static std::unique_ptr<Bundle> Open(const std::filesystem::path& path, std::string* error);
    // A bundle of nothing but its Localizable table: a loctable's text, as Tools/Strings puts a program's in it. No languages when it cannot be read.
    static std::unique_ptr<Bundle> FromLoctable(std::string_view loctable, std::string developmentRegion);
    ~Bundle();

    const std::filesystem::path& Resources() const { return resources_; }
    const std::string& Identifier() const { return identifier_; }
    const std::string& DevelopmentRegion() const { return developmentRegion_; }
    // CFBundleLocalizations, then the *.lproj directories, with the development region made sure of.
    const std::vector<std::string>& Localizations() const { return localizations_; }
    // The bundle's languages for the user's (_CFBundleCopyLanguageSearchListInBundle).
    std::vector<std::string> LanguageSearchList(const std::vector<std::string>& userLanguages) const;

    // The value of `key` in `table` ("Localizable" when empty) for the user's languages; when the key is missing,
    // `value` when not empty, else the key.
    LocalizedString Localized(std::string_view key, std::string_view value = {}, std::string_view table = {}) const;
    LocalizedString Localized(std::string_view key, std::string_view value, std::string_view table,
                              const std::vector<std::string>& userLanguages) const;

    // What a lookup met that is not ported (a loctable's device variants, a strings file in the old text form, ...).
    std::vector<std::string> Seams() const;

private:
    struct Table;
    const Table& Find(const std::string& table, const std::vector<std::string>& userLanguages) const;
    const Table& Load(const std::string& table, const std::vector<std::string>& userLanguages) const;

    std::filesystem::path resources_;
    std::string identifier_, developmentRegion_;
    std::vector<std::string> localizations_;
    mutable std::mutex mutex_;
    std::optional<Value> embedded_;   // FromLoctable's: a dictionary for each language
    mutable std::map<std::string, std::unique_ptr<Table>> tables_;
    mutable std::map<std::vector<std::string>, const Table*> found_;   // by what was asked for: the table's name, then the languages
    mutable std::vector<std::string> seams_;
};

// The format with its arguments: printf's %d %i %u (with l, ll, z, q), %f %g %e, %@, %%, positional n$, and %#@name@
// resolved through the configuration's plural rules in `locale` (the user's locale when empty).
std::string Format(const LocalizedString& format, std::span<const FormatArgument> arguments, std::string_view locale = {});

// The sub-format a plural variable chooses for `argument`; null when the rule has no string for it.
const std::string* ResolvedFormat(const Value& variable, const FormatArgument& argument, std::string_view locale);

} // namespace Glassier::Asset
