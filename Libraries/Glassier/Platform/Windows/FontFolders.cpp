#include "../FontFolders.h"

#include <windows.h>
#include <shlobj.h>

namespace Glassier::Platform {

//@own: the machine's folder, and the one a person's own go to since Windows 10
std::vector<std::filesystem::path> FontFolders() {
    std::vector<std::filesystem::path> folders;
    const auto add = [&](const KNOWNFOLDERID& id, const wchar_t* under) {
        PWSTR path = nullptr;
        if (SUCCEEDED(SHGetKnownFolderPath(id, KF_FLAG_DONT_VERIFY, nullptr, &path))) folders.push_back(std::filesystem::path(path) / under);
        CoTaskMemFree(path);
    };
    add(FOLDERID_Fonts, L""), add(FOLDERID_LocalAppData, L"Microsoft\\Windows\\Fonts");
    return folders;
}

} // namespace Glassier::Platform
