#pragma once

// What the two ends of a program's published menus share: the program's own (MainMenu.cpp) and whoever follows the one in front.
#include <cerrno>
#include <charconv>
#include <csignal>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include <sys/stat.h>

namespace Glassier::App::MenuChannel {

namespace fs = std::filesystem;

inline constexpr std::string_view kMenus = "menus.", kChoose = "choose.", kAccessory = "accessory.";

// Empty without a session's folder: nothing is published then.
inline fs::path Folder() {
    const char* const session = std::getenv("XDG_RUNTIME_DIR");
    if (session == nullptr || session[0] != '/') return {};
    const fs::path folder = fs::path(session) / "glassier-menus";
    mkdir(folder.c_str(), 0700);
    return folder;
}

struct Published {
    fs::path file;
    pid_t process = 0;
    std::string appId;
};
// The files of one kind whose process lives; those of one that ended without taking its own are taken away.
inline std::vector<Published> AllOf(std::string_view kind) {
    std::vector<Published> all;
    std::error_code failed, ignored;
    for (const auto& entry : fs::directory_iterator(Folder(), failed)) {
        const std::string name = entry.path().filename().string();
        if (!name.starts_with(kind)) continue;
        Published one{entry.path(), 0, {}};
        const char* const end = name.data() + name.size();
        const auto [at, wrong] = std::from_chars(name.data() + kind.size(), end, one.process);
        if (wrong != std::errc() || one.process <= 0 || (at != end && *at != '.')) continue;
        if (at != end) one.appId.assign(at + 1, end);
        if (kill(one.process, 0) != 0 && errno == ESRCH) fs::remove(one.file, ignored);
        else all.push_back(std::move(one));
    }
    return all;
}

} // namespace Glassier::App::MenuChannel
