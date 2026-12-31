#pragma once

#include <Glassier/Asset/Bundle.h>
#include <Glassier/Literal.h>

#include <algorithm>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

// A program's own strings in the person's language. The program has a String Catalog (.xcstrings) and its build glassier_strings(<target>
// Strings.xcstrings) (Tools/Strings), which makes <target>/Strings.h with the literal:
//
//   Text("Library Folders"_localized)
//   Text("%lld files"_localized(count))   // the plural of the language, when the catalog has one
//
// A string that is not in the catalog does not compile, nor one given other arguments than it takes. It becomes a text where a std::string is
// wanted, in the language of the view whose body runs (LanguagesKey), else the process's: written in a body it follows a change of language,
// and one kept from outside a body does not.
namespace Glassier::Asset {

// EnvironmentValues.locale's part in the strings: the languages a view is in, best first; none: the person's. A host gives the process's
// (Platform::SetProcessLanguages).
struct LanguagesKey {
    using Value = std::vector<std::string>;
    static Value DefaultValue();
};

// The languages a program's strings are in, told by its String Catalog as the program starts.
struct ProgramLanguages {
    ProgramLanguages(std::span<const std::string_view> languages, std::string_view development);
};
// Whether the program is written from right to left: its strings' language for the person's (or the process's) is. A program with no catalog is not.
bool ProgramRightToLeft();
// For this process whatever the language, as NSForceRightToLeftWritingDirection does; none: by the language again.
void ForceRightToLeft(std::optional<bool> rightToLeft);

// A string of a catalog and its arguments' letters: i an integer, f a real, @ a string.
struct KnownString {
    std::string_view key, arguments;
};

// The text of `key` for the view whose body runs.
std::string LocalizedText(const Bundle& table, std::string_view key, std::span<const FormatArgument> arguments = {});

template <class A>
consteval char ArgumentLetter() {
    using T = std::remove_cvref_t<A>;
    if constexpr (std::integral<T> && !std::same_as<T, bool> && !std::same_as<T, char>) return 'i';
    else if constexpr (std::floating_point<T>) return 'f';
    else if constexpr (std::convertible_to<A, std::string> || std::convertible_to<A, std::string_view>) return '@';
    else return '?';
}

template <class A>
FormatArgument ArgumentOf(const A& argument) {
    if constexpr (ArgumentLetter<A>() == 'i') return static_cast<std::int64_t>(argument);
    else if constexpr (ArgumentLetter<A>() == 'f') return static_cast<double>(argument);
    else if constexpr (std::convertible_to<A, std::string>) return static_cast<std::string>(argument);
    else return std::string(std::string_view(argument));
}

// A string of the catalog S.
template <class S, Literal kKey>
struct LocalizedKey {
    static consteval const KnownString* Known() {
        const KnownString* const at = std::ranges::lower_bound(S::kKnown, kKey.View(), {}, &KnownString::key);
        return at != std::end(S::kKnown) && at->key == kKey.View() ? at : nullptr;
    }
    static constexpr bool kFound = Known() != nullptr;
    static_assert(kFound, "'" + std::string(kKey.View()) + "' is not in the String Catalog: write it there, or build the target's Strings to add it");
    static consteval std::string_view Takes() {
        if constexpr (kFound) return Known()->arguments;
        else return {};
    }

    operator std::string() const {
        static_assert(!kFound || Takes().empty(), "the string takes arguments: \"...\"_localized(...)");
        return LocalizedText(S::Table(), kKey.View());
    }
    template <class... A>
    std::string operator()(const A&... arguments) const {
        static constexpr char kGiven[] = {ArgumentLetter<A>()..., '\0'};
        static_assert(!kFound || Takes() == std::string_view(kGiven), "the string takes '" + std::string(Takes()) + "' and is given '" + kGiven + "' (i an integer, f a real, @ a string)");
        const FormatArgument given[] = {ArgumentOf(arguments)..., FormatArgument{}};
        return LocalizedText(S::Table(), kKey.View(), {given, sizeof...(A)});
    }
};

} // namespace Glassier::Asset
