#pragma once

#include <Shard/Crypto.h>
#include <Shard/Recipe.h>

#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

// Catalogs that hold some of Apple's symbols: what is taken of the whole one, and the small one made of it.
namespace Shard {

// What a program takes of a symbol catalog: the names in `wanted` that it has (an older name leads to the drawing of the one that took its place),
// and the drawings Glassier reads of each. `aliases` is the catalog's name_aliases.strings. What it takes is added to `taken`.
std::optional<Cut> TakeSymbols(const std::filesystem::path& catalog, const std::filesystem::path& aliases, const std::set<std::string>& wanted, std::set<std::string>* taken, std::string* error);

// A small catalog on the disk, read back: of Shard's own making, `build` the release it was taken from.
struct Kept {
    std::string build;
    std::vector<std::uint8_t> format;
    std::map<std::string, Crypto::Buffer> names;
    std::map<Crypto::Buffer, Crypto::Buffer> drawings;
};

// Whether a catalog on the disk, a small one of `build` or a whole one, has everything `cut` asks for.
bool Holds(const std::filesystem::path& catalog, const std::string& build, const Cut& cut);
// Nothing for a file that is not there or is not one of Shard's.
std::optional<Kept> ReadKept(const std::filesystem::path& catalog);
// The small catalog's bytes, which Glassier reads as any other.
Crypto::Buffer WriteKept(const Kept& kept);
// A property list with nothing in it: the small catalog has its older names written out.
Crypto::Buffer NoAliases();

} // namespace Shard
