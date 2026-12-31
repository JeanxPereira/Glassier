#include <Glassier/Platform/OpenAddress.h>

#include <windows.h>
#include <shellapi.h>

namespace Glassier::Platform {

//@own: the default browser, by the shell
bool OpenAddress(const std::string& address, std::string* error) {
    const auto failed = [error](const std::string& why) {
        if (error != nullptr) *error = why;
        return false;
    };
    if (!address.starts_with("https://") && !address.starts_with("http://")) return failed("the address is not http or https");
    std::wstring wide(static_cast<std::size_t>(MultiByteToWideChar(CP_UTF8, 0, address.c_str(), -1, nullptr, 0)), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, address.c_str(), -1, wide.data(), static_cast<int>(wide.size()));
    SHELLEXECUTEINFOW start{};
    start.cbSize = sizeof start, start.fMask = SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI, start.lpFile = wide.c_str(), start.nShow = SW_SHOWNORMAL;
    return ShellExecuteExW(&start) || failed("the system did not open the address (error " + std::to_string(GetLastError()) + ")");
}

} // namespace Glassier::Platform
