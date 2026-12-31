#include "../SystemLocale.h"

#include <windows.h>

#include <cstddef>
#include <cwchar>

namespace Glassier::Platform {

namespace {

//@own: a wide string of ASCII identifiers narrowed
std::string Narrow(const wchar_t* text, std::size_t length) {
    std::string out;
    for (std::size_t i = 0; i < length; ++i) out += text[i] < 0x80 ? static_cast<char>(text[i]) : '?';
    return out;
}

} // namespace

//@own: GetUserPreferredUILanguages, Windows' list of the user's display languages in order
std::vector<std::string> SystemLanguages() {
    ULONG count = 0, size = 0;
    if (!GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count, nullptr, &size) || size == 0) return {};
    std::wstring buffer(size, L'\0');
    if (!GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count, buffer.data(), &size)) return {};
    std::vector<std::string> languages;
    for (const wchar_t* at = buffer.c_str(); *at != L'\0'; at += wcslen(at) + 1) languages.push_back(Narrow(at, wcslen(at)));
    return languages;
}

//@own: GetUserDefaultLocaleName
std::string SystemLocale() {
    wchar_t name[LOCALE_NAME_MAX_LENGTH] = {};
    const int length = GetUserDefaultLocaleName(name, LOCALE_NAME_MAX_LENGTH);
    return length <= 1 ? std::string() : Narrow(name, static_cast<std::size_t>(length - 1));
}

//@own: LOCALE_ITIME, 0 for AM/PM
std::optional<bool> SystemTwelveHourClock() {
    DWORD twentyFour = 0;
    if (GetLocaleInfoEx(LOCALE_NAME_USER_DEFAULT, LOCALE_ITIME | LOCALE_RETURN_NUMBER, reinterpret_cast<wchar_t*>(&twentyFour), sizeof twentyFour / sizeof(wchar_t)) == 0) return std::nullopt;
    return twentyFour == 0;
}

} // namespace Glassier::Platform
