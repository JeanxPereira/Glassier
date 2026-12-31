#include "Window/MonitorColor.h"

#include <windows.h>
#include <DispatcherQueue.h>
#include <roapi.h>
#include <windows.foundation.h>
#include <windows.graphics.display.h>
#include <windows.graphics.display.interop.h>
#include <windows.system.h>
#include <wrl.h>
#include <wrl/event.h>
#include <wrl/wrappers/corewrappers.h>

#include <cwchar>
#include <utility>
#include <vector>

#pragma clang diagnostic ignored "-Wlanguage-extension-token"

namespace Glassier::Platform {

using Microsoft::WRL::ComPtr;
using Microsoft::WRL::Wrappers::HStringReference;
namespace WRL = Microsoft::WRL;
namespace Foundation = ABI::Windows::Foundation;
namespace Display = ABI::Windows::Graphics::Display;
namespace System = ABI::Windows::System;

namespace {

using Changed = Foundation::ITypedEventHandler<Display::DisplayInformation*, IInspectable*>;

//@own: the queue the runtime tells this thread's windows through, made once and kept as long as the thread
bool HasQueue() {
    ComPtr<System::IDispatcherQueueStatics> queues;
    ComPtr<System::IDispatcherQueue> queue;
    if (FAILED(RoGetActivationFactory(HStringReference(RuntimeClass_Windows_System_DispatcherQueue).Get(), IID_PPV_ARGS(&queues)))) return false;
    if (SUCCEEDED(queues->GetForCurrentThread(&queue)) && queue) return true;
    // The queue ends with the thread: its controller is not given back before.
    System::IDispatcherQueueController* controller = nullptr;
    return SUCCEEDED(CreateDispatcherQueueController({sizeof(DispatcherQueueOptions), DQTYPE_THREAD_CURRENT, DQTAT_COM_NONE}, &controller));
}

// The system's word that the colour of a window's monitor changed.
class Watch {
public:
    //@own: nothing is told where this Windows has no such word
    Watch(HWND window, std::function<void()> changed) {
        CO_MTA_USAGE_COOKIE cookie{};
        static const HRESULT started = CoIncrementMTAUsage(&cookie);
        ComPtr<IDisplayInformationStaticsInterop> displays;
        if (FAILED(started) || !HasQueue() ||
            FAILED(RoGetActivationFactory(HStringReference(RuntimeClass_Windows_Graphics_Display_DisplayInformation).Get(), IID_PPV_ARGS(&displays))) ||
            FAILED(displays->GetForWindow(window, IID_PPV_ARGS(&display_))))
            return;
        const auto handler = WRL::Callback<Changed>([tell = std::move(changed)](Display::IDisplayInformation*, IInspectable*) { return tell(), S_OK; });
        display_->add_AdvancedColorInfoChanged(handler.Get(), &token_);
    }
    //@own: nothing is told after it
    ~Watch() {
        if (display_ && token_.value != 0) display_->remove_AdvancedColorInfoChanged(token_);
    }
    Watch(const Watch&) = delete;
    Watch& operator=(const Watch&) = delete;

private:
    ComPtr<Display::IDisplayInformation5> display_;
    EventRegistrationToken token_{};
};

} // namespace

//@own: what the display configuration says of the monitor
MonitorColor ColorOf(void* monitor) {
    MonitorColor color;
    MONITORINFOEXW description{};
    description.cbSize = sizeof description;
    UINT32 paths = 0, modes = 0;
    if (!GetMonitorInfoW(static_cast<HMONITOR>(monitor), &description) || GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &paths, &modes) != ERROR_SUCCESS) return color;
    std::vector<DISPLAYCONFIG_PATH_INFO> path(paths);
    std::vector<DISPLAYCONFIG_MODE_INFO> mode(modes);
    if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &paths, path.data(), &modes, mode.data(), nullptr) != ERROR_SUCCESS) return color;
    for (UINT32 i = 0; i < paths; ++i) {
        DISPLAYCONFIG_SOURCE_DEVICE_NAME name{};
        name.header = {DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME, sizeof name, path[i].sourceInfo.adapterId, path[i].sourceInfo.id};
        if (DisplayConfigGetDeviceInfo(&name.header) != ERROR_SUCCESS || std::wcscmp(name.viewGdiDeviceName, description.szDevice) != 0) continue;
        const auto header = [&](DISPLAYCONFIG_DEVICE_INFO_TYPE type, std::size_t size) {
            return DISPLAYCONFIG_DEVICE_INFO_HEADER{type, static_cast<UINT32>(size), path[i].targetInfo.adapterId, path[i].targetInfo.id};
        };
        // The first is of Windows 11 24H2; before it the older one says the same, a monitor of managed colour without HDR by its enforced wide gamut.
        DISPLAYCONFIG_GET_ADVANCED_COLOR_INFO_2 now{};
        now.header = header(DISPLAYCONFIG_DEVICE_INFO_GET_ADVANCED_COLOR_INFO_2, sizeof now);
        DISPLAYCONFIG_GET_ADVANCED_COLOR_INFO before{};
        before.header = header(DISPLAYCONFIG_DEVICE_INFO_GET_ADVANCED_COLOR_INFO, sizeof before);
        if (DisplayConfigGetDeviceInfo(&now.header) == ERROR_SUCCESS)
            color.linear = now.advancedColorActive != 0, color.hdr = now.activeColorMode == DISPLAYCONFIG_ADVANCED_COLOR_MODE_HDR;
        else if (DisplayConfigGetDeviceInfo(&before.header) == ERROR_SUCCESS)
            color.linear = before.advancedColorEnabled != 0, color.hdr = color.linear && before.wideColorEnforced == 0;
        // Without HDR, 1 is the monitor's own white, whatever level is kept for it.
        DISPLAYCONFIG_SDR_WHITE_LEVEL level{};
        level.header = header(DISPLAYCONFIG_DEVICE_INFO_GET_SDR_WHITE_LEVEL, sizeof level);
        if (color.hdr && DisplayConfigGetDeviceInfo(&level.header) == ERROR_SUCCESS && level.SDRWhiteLevel > 0) color.white = level.SDRWhiteLevel / 1000.0;
        break;
    }
    return color;
}

struct WindowColor::Impl {
    HWND window = nullptr;
    std::function<void()> changed;
    HMONITOR monitor = nullptr;
    MonitorColor color;
    std::unique_ptr<Watch> watch;   // while the monitor is in HDR
};

//@own: nothing is asked yet
WindowColor::WindowColor(void* window, std::function<void()> changed) : impl_(std::make_unique<Impl>()) {
    impl_->window = static_cast<HWND>(window), impl_->changed = std::move(changed);
}

//@own: defined where Impl is complete
WindowColor::~WindowColor() = default;

//@own: accessor
const MonitorColor& WindowColor::Get() const { return impl_->color; }

//@own: the monitor's colour, watched while it is one whose white the user moves
bool WindowColor::Refresh() {
    Impl& impl = *impl_;
    impl.monitor = MonitorFromWindow(impl.window, MONITOR_DEFAULTTONEAREST);
    const MonitorColor before = std::exchange(impl.color, ColorOf(impl.monitor));
    if (!impl.color.hdr) impl.watch.reset();
    else if (!impl.watch) impl.watch = std::make_unique<Watch>(impl.window, impl.changed);
    return impl.color != before;
}

//@own: as Refresh, on another monitor
bool WindowColor::Moved() { return MonitorFromWindow(impl_->window, MONITOR_DEFAULTTONEAREST) != impl_->monitor && Refresh(); }

} // namespace Glassier::Platform
