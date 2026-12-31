#include "MenuChannel.h"

#include <GlassierApp/MainMenu.h>

#include <cstddef>
#include <cstring>
#include <functional>
#include <mutex>
#include <string>
#include <utility>

namespace Glassier::App {

using namespace MenuChannel;

namespace {

constexpr wchar_t kPublisherClass[] = L"GlassierMainMenu";
// Room for any menu's text (a standard one's is about 6 KB), of one size so that another menu fits where the one before was.
constexpr std::size_t kBlockBytes = std::size_t{1} << 18;

// An item chosen in the bar: its number.
UINT ChooseMessage() {
    static const UINT message = RegisterWindowMessageW(L"GlassierMainMenuChoose");
    return message;
}
std::wstring BlockName(DWORD process) { return L"Local\\GlassierMainMenu." + std::to_wstring(process); }

// Both ends are windows that are never shown, each on its own thread; message-only windows hear no broadcast, so the watchers are told one
// by one.
void Tell(DWORD process) {
    for (HWND watcher = nullptr; (watcher = FindWindowExW(HWND_MESSAGE, watcher, kWatcherClass, nullptr)) != nullptr;) PostMessageW(watcher, PublishedMessage(), process, 0);
}

HWND PublisherOf(DWORD process) {
    for (HWND window = nullptr; (window = FindWindowExW(HWND_MESSAGE, window, kPublisherClass, nullptr)) != nullptr;) {
        DWORD owner = 0;
        GetWindowThreadProcessId(window, &owner);
        if (owner == process) return window;
    }
    return nullptr;
}

// The published text of a process; empty when it publishes none.
std::string PublishedText(DWORD process) {
    const HANDLE block = OpenFileMappingW(FILE_MAP_READ, FALSE, BlockName(process).c_str());
    if (block == nullptr) return {};
    std::string text;
    if (const void* const view = MapViewOfFile(block, FILE_MAP_READ, 0, 0, 0); view != nullptr) {
        MEMORY_BASIC_INFORMATION region{};
        if (VirtualQuery(view, &region, sizeof region) != 0 && region.RegionSize <= kBlockBytes) {
            const char* const bytes = static_cast<const char*>(view);
            text.assign(bytes, strnlen(bytes, region.RegionSize));
        }
        UnmapViewOfFile(view);
    }
    CloseHandle(block);
    return text;
}

} // namespace

struct MainMenu::State {
    std::mutex mutex;
    AppMenus app;
    HANDLE block = nullptr;
    Listener listener;

    // The text over the one before. A bar that reads in the middle of it is told again after.
    void Publish() {
        const std::string text = WriteMenus(app);
        if (block == nullptr || text.size() + 1 > kBlockBytes) return;
        if (void* const view = MapViewOfFile(block, FILE_MAP_WRITE, 0, 0, 0); view != nullptr) {
            std::memcpy(view, text.c_str(), text.size() + 1);
            UnmapViewOfFile(view);
        }
    }
};

MainMenu::MainMenu(AppMenus app) : state_(std::make_unique<State>()) {
    state_->app = std::move(app);
    state_->block = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, static_cast<DWORD>(kBlockBytes), BlockName(GetCurrentProcessId()).c_str());
    if (state_->block == nullptr) return;
    state_->Publish();
    const auto procedure = [](HWND window, UINT message, WPARAM w, LPARAM l) -> LRESULT {
        auto* const state = reinterpret_cast<State*>(GetWindowLongPtrW(window, GWLP_USERDATA));
        if (state == nullptr || message != ChooseMessage()) return DefWindowProcW(window, message, w, l);
        // Run with the menu let go of: what it does may set another.
        std::function<void()> action;
        {
            std::lock_guard<std::mutex> lock(state->mutex);
            if (const Components::MenuItem* const item = ItemAt(state->app, static_cast<std::size_t>(w)); item != nullptr && item->enabled) action = item->action;
        }
        if (action) action();
        return 0;
    };
    state_->listener.Start(kPublisherClass, procedure, state_.get(), [] { Tell(GetCurrentProcessId()); }, [] {});
}

MainMenu::~MainMenu() {
    state_->listener.Stop();
    if (state_->block != nullptr) CloseHandle(state_->block), Tell(GetCurrentProcessId());
}

void MainMenu::Set(AppMenus app) {
    {
        std::lock_guard<std::mutex> lock(state_->mutex);
        state_->app = std::move(app);
        state_->Publish();
    }
    Tell(GetCurrentProcessId());
}

AccessoryProgram::AccessoryProgram() : mark_(CreateMutexW(nullptr, FALSE, AccessoryName(GetCurrentProcessId()).c_str())) {}
AccessoryProgram::~AccessoryProgram() {
    if (mark_ != nullptr) CloseHandle(mark_);
}

std::optional<AppMenus> MenusOfProcess(std::uint32_t process) {
    const std::string text = PublishedText(process);
    if (text.empty()) return std::nullopt;
    return ReadMenus(text, [process](std::size_t item) {
        const HWND publisher = PublisherOf(process);
        if (publisher == nullptr) return;
        // What the item does may bring one of the program's windows to the front.
        AllowSetForegroundWindow(process);
        PostMessageW(publisher, ChooseMessage(), item, 0);
    });
}

} // namespace Glassier::App
