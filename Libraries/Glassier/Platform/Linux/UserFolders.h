#pragma once

// The person's folders by the XDG base directory rules: the variable when it names an absolute path, else its place under the home.
#include <cstdlib>
#include <filesystem>

namespace Glassier::Platform {

//@own: one base directory; empty when there is no home either
inline std::filesystem::path UserFolder(const char* variable, const char* underHome) {
    if (const char* chosen = std::getenv(variable); chosen != nullptr && chosen[0] == '/') return std::filesystem::path(chosen);
    const char* home = std::getenv("HOME");
    return home == nullptr || home[0] == '\0' ? std::filesystem::path() : std::filesystem::path(home) / underHome;
}

} // namespace Glassier::Platform
