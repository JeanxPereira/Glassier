#include <GlassierApp/App.h>
#include <GlassierApp/Window.h>

#include <Glassier/Platform/DesktopPortal.h>
#include <Glassier/Platform/ImageIo.h>

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <system_error>
#include <utility>
#include <vector>

namespace Glassier::App {

namespace {

// Where the desktop's entries and icons are, the person's own first (XDG base directories).
std::vector<std::filesystem::path> DataPlaces() {
    std::vector<std::filesystem::path> places;
    if (const std::filesystem::path own = DataFolder(); !own.empty()) places.push_back(own.parent_path());
    const char* const named = std::getenv("XDG_DATA_DIRS");
    std::string_view rest = named != nullptr && named[0] != '\0' ? named : "/usr/local/share:/usr/share";
    while (!rest.empty()) {
        const std::size_t end = rest.find(':');
        if (end != 0) places.emplace_back(rest.substr(0, end));
        rest.remove_prefix(end == std::string_view::npos ? rest.size() : end + 1);
    }
    return places;
}

// The Icon of an entry's own group; empty without one.
std::string EntryIcon(const std::filesystem::path& entry) {
    std::ifstream in(entry);
    bool own = false;
    for (std::string line; std::getline(in, line);) {
        if (line.starts_with('[')) own = line == "[Desktop Entry]";
        else if (own && line.starts_with("Icon=")) return line.substr(5);
    }
    return {};
}

std::shared_ptr<const Image> Picture(const std::filesystem::path& file) {
    std::string ignored;
    Image icon = LoadPng(file.wstring(), &ignored);
    return icon.width > 0 ? std::make_shared<const Image>(std::move(icon)) : nullptr;
}

} // namespace

std::filesystem::path ExecutableFile() {
    std::error_code failed;
    const std::filesystem::path file = std::filesystem::read_symlink("/proc/self/exe", failed);
    return failed ? std::filesystem::path() : file;
}

std::filesystem::path ExecutableFolder() { return ExecutableFile().parent_path(); }

// $XDG_DATA_HOME, else ~/.local/share.
std::filesystem::path DataFolder() {
    if (const char* chosen = std::getenv("XDG_DATA_HOME"); chosen != nullptr && chosen[0] == '/') return std::filesystem::path(chosen) / "Glassier";
    const char* home = std::getenv("HOME");
    return home == nullptr || home[0] == '\0' ? std::filesystem::path() : std::filesystem::path(home) / ".local/share/Glassier";
}

Appearance SystemAppearance() { return Platform::PortalPrefersDark().value_or(false) ? Appearance::Dark : Appearance::Light; }

bool SystemReduceMotion() { return !Platform::PortalAnimations().value_or(true); }

// The portal has the setting (org.freedesktop.appearance contrast); it is not asked yet.
bool SystemIncreasedContrast() { return false; }

void ReportFailure(std::string_view program, std::string_view what) {
    std::fprintf(stderr, "%.*s: %.*s\n", static_cast<int>(program.size()), program.data(), static_cast<int>(what.size()), what.data());
}

void Log(std::string_view line) { std::fprintf(stderr, "%.*s\n", static_cast<int>(line.size()), line.data()), std::fflush(stderr); }

// A Wayland program does not choose the focus: the compositor gives it by the person's own rules, whatever is asked here.
void KeepWindowInactive() {}

// Asked of fontconfig's own program: which files a desktop's fonts are is its configuration's to say.
std::filesystem::path DesktopFont() {
    std::string file;
    if (std::FILE* const asked = popen("fc-match -f '%{file}' system-ui 2>/dev/null", "re")) {
        char part[512];
        while (const std::size_t got = std::fread(part, 1, sizeof part, asked)) file.append(part, got);
        pclose(asked);
    }
    return file;
}

// The entry is named as the window's app id, the executable; of its icon the largest there is.
std::shared_ptr<const Image> OwnIcon() {
    std::error_code ignored;
    const std::string program = ExecutableFile().filename().string();
    for (const std::filesystem::path& data : DataPlaces()) {
        const std::string name = EntryIcon(data / "applications" / (program + ".desktop"));
        if (name.empty()) continue;
        if (name.front() == '/') return Picture(name);
        for (const std::filesystem::path& icons : DataPlaces())
            for (const int side : {1024, 512, 256, 192, 128, 96, 72, 64, 48, 32})
                if (const std::filesystem::path file = icons / "icons/hicolor" / (std::to_string(side) + "x" + std::to_string(side)) / "apps" / (name + ".png"); std::filesystem::exists(file, ignored))
                    return Picture(file);
        return nullptr;
    }
    return nullptr;
}

} // namespace Glassier::App
