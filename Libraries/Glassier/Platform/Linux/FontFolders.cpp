#include "../FontFolders.h"

#include "UserFolders.h"

#include <cstdlib>
#include <string>

namespace Glassier::Platform {

//@own: fontconfig's own folders: `fonts` under each data directory, and the old one in the home
std::vector<std::filesystem::path> FontFolders() {
    std::vector<std::filesystem::path> folders;
    if (const std::filesystem::path data = UserFolder("XDG_DATA_HOME", ".local/share"); !data.empty()) folders.push_back(data / "fonts");
    if (const char* home = std::getenv("HOME"); home != nullptr && home[0] != '\0') folders.push_back(std::filesystem::path(home) / ".fonts");
    const char* const given = std::getenv("XDG_DATA_DIRS");
    const std::string places = given != nullptr && given[0] != '\0' ? given : "/usr/local/share:/usr/share";
    for (std::size_t from = 0; from <= places.size();) {
        const std::size_t to = std::min(places.find(':', from), places.size());
        if (to > from) folders.push_back(std::filesystem::path(places.substr(from, to - from)) / "fonts");
        from = to + 1;
    }
    return folders;
}

} // namespace Glassier::Platform
