#pragma once

// What the two ends of a program's published menus share: the program's own (MainMenu.cpp) and whoever follows the one in front.
#include <windows.h>

#include <condition_variable>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <utility>

namespace Glassier::App::MenuChannel {

inline constexpr wchar_t kWatcherClass[] = L"GlassierFrontMenuWatcher";
// A program's menu is there or gone: its process.
inline UINT PublishedMessage() {
    static const UINT message = RegisterWindowMessageW(L"GlassierMainMenuPublished");
    return message;
}

inline std::wstring AccessoryName(DWORD process) { return L"Local\\GlassierAccessory." + std::to_wstring(process); }
inline bool IsAccessory(DWORD process) {
    const HANDLE mark = OpenMutexW(SYNCHRONIZE, FALSE, AccessoryName(process).c_str());
    if (mark != nullptr) CloseHandle(mark);
    return mark != nullptr;
}

// A thread with a message-only window, there when the constructor returns.
struct Listener {
    std::thread thread;
    std::mutex mutex;
    std::condition_variable ready;
    bool started = false;
    HWND window = nullptr;

    void Start(const wchar_t* name, WNDPROC procedure, void* state, std::function<void()> begin, std::function<void()> end) {
        thread = std::thread([this, name, procedure, state, begin = std::move(begin), end = std::move(end)] {
            WNDCLASSW shape{};
            shape.lpfnWndProc = procedure, shape.hInstance = GetModuleHandleW(nullptr), shape.lpszClassName = name;
            RegisterClassW(&shape);
            const HWND made = CreateWindowExW(0, name, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, shape.hInstance, nullptr);
            if (made != nullptr) SetWindowLongPtrW(made, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(state));
            {
                std::lock_guard<std::mutex> lock(mutex);
                window = made, started = true;
            }
            ready.notify_all();
            if (made == nullptr) return;
            begin();
            MSG message;
            while (GetMessageW(&message, nullptr, 0, 0) > 0) DispatchMessageW(&message);
            end();
            DestroyWindow(made);
        });
        std::unique_lock<std::mutex> lock(mutex);
        ready.wait(lock, [this] { return started; });
    }
    void Stop() {
        if (window != nullptr) PostThreadMessageW(GetThreadId(thread.native_handle()), WM_QUIT, 0, 0);
        if (thread.joinable()) thread.join();
    }
};

} // namespace Glassier::App::MenuChannel
