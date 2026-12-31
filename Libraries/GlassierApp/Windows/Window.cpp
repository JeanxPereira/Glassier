#include <GlassierApp/Window.h>

#include <windows.h>

#include <cwchar>

namespace Glassier::App {

void KeepWindowInactive() {
    EnumThreadWindows(GetCurrentThreadId(), [](HWND window, LPARAM) -> BOOL {
        wchar_t name[64]{};
        GetClassNameW(window, name, 64);
        if (std::wcscmp(name, L"GlassierWindowHostMain") == 0) SetWindowLongPtrW(window, GWL_EXSTYLE, GetWindowLongPtrW(window, GWL_EXSTYLE) | WS_EX_NOACTIVATE);
        return TRUE;
    }, 0);
}

} // namespace Glassier::App
