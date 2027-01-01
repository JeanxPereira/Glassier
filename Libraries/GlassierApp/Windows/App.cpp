#include <GlassierApp/App.h>

#include <Glassier/Platform/ImageIo.h>

#include <windows.h>

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <span>
#include <system_error>

namespace Glassier::App {

namespace {

std::span<const std::uint8_t> Resource(LPCWSTR name, LPCWSTR type) {
    const HRSRC found = FindResourceW(nullptr, name, type);
    const HGLOBAL loaded = found != nullptr ? LoadResource(nullptr, found) : nullptr;
    const void* bytes = loaded != nullptr ? LockResource(loaded) : nullptr;
    return bytes != nullptr ? std::span(static_cast<const std::uint8_t*>(bytes), SizeofResource(nullptr, found)) : std::span<const std::uint8_t>();
}

} // namespace

std::filesystem::path ExecutableFile() {
    wchar_t path[MAX_PATH]{};
    const DWORD length = GetModuleFileNameW(nullptr, path, MAX_PATH);
    return length == 0 || length >= MAX_PATH ? std::filesystem::path() : std::filesystem::path(path);
}

std::filesystem::path ExecutableFolder() { return ExecutableFile().parent_path(); }

std::filesystem::path DataFolder() {
    wchar_t path[MAX_PATH]{};
    const DWORD length = GetEnvironmentVariableW(L"LOCALAPPDATA", path, MAX_PATH);
    return length == 0 || length >= MAX_PATH ? std::filesystem::path() : std::filesystem::path(path) / "Glassier";
}

std::filesystem::path DesktopFont() {
    wchar_t windows[MAX_PATH]{};
    GetWindowsDirectoryW(windows, MAX_PATH);
    const std::filesystem::path fonts = std::filesystem::path(windows) / "Fonts", variable = fonts / "SegUIVar.ttf";
    std::error_code ignored;
    return std::filesystem::exists(variable, ignored) ? variable : fonts / "segoeui.ttf";
}

Appearance SystemAppearance() {
    DWORD value = 1, size = sizeof value;
    const LSTATUS status = RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &value, &size);
    return status == ERROR_SUCCESS && value == 0 ? Appearance::Dark : Appearance::Light;
}

bool SystemReduceMotion() {
    BOOL animations = TRUE;
    return SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animations, 0) && !animations;
}

bool SystemIncreasedContrast() {
    HIGHCONTRASTW contrast{};
    contrast.cbSize = sizeof contrast;
    return SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof contrast, &contrast, 0) && (contrast.dwFlags & HCF_HIGHCONTRASTON) != 0;
}

void ReportFailure(std::string_view program, std::string_view what) {
    std::fprintf(stderr, "%.*s: %.*s\n", static_cast<int>(program.size()), program.data(), static_cast<int>(what.size()), what.data());
    // A console, a pipe or a file takes stderr; without one the person sees a box.
    if (GetStdHandle(STD_ERROR_HANDLE) == nullptr) MessageBoxA(nullptr, std::string(what).c_str(), std::string(program).c_str(), MB_OK | MB_ICONERROR);
}

void Log(std::string_view line) {
    static const bool ready = [] {
        // A window program has no stderr unless it was given one.
        if (GetStdHandle(STD_ERROR_HANDLE) != nullptr || !AttachConsole(ATTACH_PARENT_PROCESS)) return true;
        FILE* console = nullptr;
        (void)freopen_s(&console, "CONOUT$", "w", stderr);
        return true;
    }();
    (void)ready;
    const std::string whole = std::string(line) + "\n";
    std::fputs(whole.c_str(), stderr), std::fflush(stderr);
    OutputDebugStringA(whole.c_str());
}

std::shared_ptr<const Image> OwnIcon() {
    // A group (GRPICONDIR): 6 bytes, then 14 for each icon, its width first (0 is 256) and the number of its resource last.
    const std::span<const std::uint8_t> group = Resource(MAKEINTRESOURCEW(1), RT_GROUP_ICON);
    int largest = 0;
    WORD number = 0;
    for (std::size_t at = 6; at + 14 <= group.size(); at += 14)
        if (const int width = group[at] != 0 ? group[at] : 256; width > largest) largest = width, std::memcpy(&number, &group[at + 12], sizeof number);
    if (largest == 0) return nullptr;
    std::string ignored;
    Image icon = LoadImageBytes(Resource(MAKEINTRESOURCEW(number), RT_ICON), 0, &ignored);
    return icon.width > 0 ? std::make_shared<const Image>(std::move(icon)) : nullptr;
}

} // namespace Glassier::App
