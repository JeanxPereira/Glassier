#include <Glassier/Platform/InputStatus.h>

#include <windows.h>

namespace Glassier::Platform {

namespace {

//@own: UTF-16 as UTF-8
std::string Utf8Of(const wchar_t* text) {
    const int size = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
    if (size <= 1) return {};
    std::string out(static_cast<std::size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text, -1, out.data(), size, nullptr, nullptr);
    out.pop_back();
    return out;
}

} // namespace

//@own: the layout's name in the registry's list of keyboards, and only with more than one installed, as LUI2InputMethodViewController asks
std::string InputSourceName() {
    wchar_t id[KL_NAMELENGTH] = {};
    if (GetKeyboardLayoutList(0, nullptr) < 2 || !GetKeyboardLayoutNameW(id)) return {};
    const std::wstring key = std::wstring(L"SYSTEM\\CurrentControlSet\\Control\\Keyboard Layouts\\") + id;
    wchar_t name[256] = {};
    DWORD size = sizeof(name);
    if (RegGetValueW(HKEY_LOCAL_MACHINE, key.c_str(), L"Layout Text", RRF_RT_REG_SZ, nullptr, name, &size) != ERROR_SUCCESS) return {};
    return Utf8Of(name);
}

//@own: the session's last input as GetLastInputInfo keeps it, in the tick count's milliseconds (both wrap together)
std::optional<double> SecondsSinceInput() {
    LASTINPUTINFO info{sizeof(LASTINPUTINFO), 0};
    if (!GetLastInputInfo(&info)) return std::nullopt;
    return static_cast<DWORD>(GetTickCount() - info.dwTime) / 1000.0;
}

} // namespace Glassier::Platform
