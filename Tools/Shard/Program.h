#pragma once

#include <Shard/Network.h>

#include <cstdint>
#include <filesystem>
#include <optional>
#include <set>
#include <string>

namespace Shard {

// What a program says it uses, read from the sections it keeps it in: symbols' names (Glassier/Symbol/Name.h) and files (Glassier/Asset/Locations.h).
struct Uses {
    std::set<std::string> symbols, files;
};
std::optional<Uses> UsesOf(const std::filesystem::path& program, std::string* error);

// Where the system's image begins in a release's file (a zip): its largest entry, which is stored as it is.
std::optional<std::uint64_t> ArchiveIn(const Remote& remote, std::string* error);

} // namespace Shard
