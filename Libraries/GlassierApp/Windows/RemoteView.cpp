#include <GlassierApp/RemoteView.h>

#include <windows.h>
#include <winternl.h>

#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace Glassier::App {

namespace {

// The command line a process was started with; empty when the system does not tell.
std::wstring CommandLineOf(HANDLE process) {
    using Query = NTSTATUS(NTAPI*)(HANDLE, PROCESSINFOCLASS, PVOID, ULONG, PULONG);
    static const Query query = reinterpret_cast<Query>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryInformationProcess")));
    const auto kCommandLine = static_cast<PROCESSINFOCLASS>(60);   // ProcessCommandLineInformation, a UNICODE_STRING with its text after it
    ULONG size = 0;
    if (query == nullptr) return {};
    query(process, kCommandLine, nullptr, 0, &size);
    if (size < sizeof(UNICODE_STRING)) return {};
    std::vector<UNICODE_STRING> words(size / sizeof(UNICODE_STRING) + 1);
    if (query(process, kCommandLine, words.data(), static_cast<ULONG>(words.size() * sizeof(UNICODE_STRING)), &size) < 0) return {};
    return words[0].Buffer == nullptr ? std::wstring() : std::wstring(words[0].Buffer, words[0].Length / sizeof(wchar_t));
}

// RustDesk's connection manager: a process of its own (--cm) with a window, there while somebody is connected.
bool RustDeskConnected() {
    for (HWND window = nullptr; (window = FindWindowExW(nullptr, window, L"FLUTTER_RUNNER_WIN32_WINDOW", nullptr)) != nullptr;) {
        DWORD id = 0;
        GetWindowThreadProcessId(window, &id);
        const std::unique_ptr<void, decltype(&CloseHandle)> process(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, id), &CloseHandle);
        if (!process) continue;
        wchar_t path[MAX_PATH]{};
        DWORD length = MAX_PATH;
        if (!QueryFullProcessImageNameW(process.get(), 0, path, &length)) continue;
        const std::wstring_view file(path, length);
        const std::wstring_view name = file.substr(file.find_last_of(L'\\') + 1);
        if (_wcsicmp(std::wstring(name).c_str(), L"rustdesk.exe") == 0 && CommandLineOf(process.get()).find(L"--cm") != std::wstring::npos) return true;
    }
    return false;
}

} // namespace

bool ScreenSeenRemotely() { return GetSystemMetrics(SM_REMOTESESSION) != 0 || RustDeskConnected(); }

struct RemoteViewWatcher::State {
    std::jthread thread;
};

RemoteViewWatcher::RemoteViewWatcher(std::function<void(bool seen)> changed) : state_(std::make_unique<State>()) {
    state_->thread = std::jthread([changed = std::move(changed)](std::stop_token stop) {
        std::mutex mutex;
        std::condition_variable_any waits;
        std::unique_lock<std::mutex> lock(mutex);
        for (std::optional<bool> last; !stop.stop_requested(); waits.wait_for(lock, stop, std::chrono::seconds(2), [] { return false; }))
            if (const bool seen = ScreenSeenRemotely(); last != seen) last = seen, changed(seen);
    });
}

RemoteViewWatcher::~RemoteViewWatcher() = default;

} // namespace Glassier::App
