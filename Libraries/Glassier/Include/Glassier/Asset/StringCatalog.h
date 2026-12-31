#pragma once

#include <Glassier/Asset/PropertyList.h>

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// A String Catalog (.xcstrings, Xcode's JSON of every string in every language) as a program is built with it: what Tools/Strings writes from it is
// a loctable, which Asset::Bundle looks up as any of the system's. Nothing here runs in a program.
namespace Glassier::Asset {

struct CompiledStrings {
    std::string sourceLanguage;
    std::vector<std::string> languages;             // every one that has a translation, the source's too, by name
    // The strings by key, and what each takes: a letter for each argument in order, i an integer, f a real, @ a string.
    std::map<std::string, std::string> arguments;
    Value loctable;                                 // a dictionary for each language, every key in every one
    std::vector<std::string> warnings;              // what a language has no translation of, and what one leaves out
};

// Nothing and *error when it is not a catalog, or a translation takes other arguments than its source. A string without a translation has the
// source's in that language, plural rules with it.
std::optional<CompiledStrings> CompileStringCatalog(std::string_view json, std::string* error);

// The strings a source file writes as "..."_localized, comments aside.
std::vector<std::string> LocalizedKeys(std::string_view source);
// The catalog with `keys` it did not have, without translations; nothing when it has them all. *error when it is not a catalog.
std::optional<std::string> AddKeys(std::string_view json, const std::vector<std::string>& keys, std::string* error);

} // namespace Glassier::Asset
