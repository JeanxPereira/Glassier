#pragma once

#include <Shard/Recipe.h>

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <string>

// Brings to this machine what a program must have of macOS: from Apple's server, and only the blocks of the system's image that hold it. The
// files are put at their macOS paths under a root every program over Glassier shares; one that is there already is never written over.
namespace Shard {

// What of `recipe` is not under `root` yet.
Recipe Missing(const Recipe& recipe, const std::filesystem::path& root);
inline bool Nothing(const Recipe& recipe) { return recipe.files.empty() && recipe.folders.empty(); }
// How many bytes have to come for it.
std::uint64_t Weight(const Recipe& recipe);

struct Progress {
    std::atomic<std::uint64_t> arrived = 0;   // bytes, of Weight's
    std::atomic<bool> stop = false;   // set to give up: what was not finished is not left behind
};

// Fetches `missing` into `root`. False (and *error set) when the network, a block or the disk fails; `error` is empty when it was stopped.
bool Fetch(const Recipe& missing, const std::filesystem::path& root, Progress* progress, std::string* error);

} // namespace Shard
