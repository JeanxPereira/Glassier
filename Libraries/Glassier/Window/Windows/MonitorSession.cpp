#include "Window/MonitorSession.h"

#include <windows.h>
#include <d3d11_4.h>
#include <dxgi1_6.h>
#include <roapi.h>
#include <windows.foundation.h>
#include <windows.foundation.collections.h>
#include <windows.foundation.metadata.h>
#include <windows.graphics.capture.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>
#include <windows.ui.h>
#include <wrl.h>
#include <wrl/event.h>
#include <wrl/wrappers/corewrappers.h>

#include <cstdint>
#include <cstdio>
#include <utility>

#pragma clang diagnostic ignored "-Wlanguage-extension-token"

namespace Glassier::Platform {

using ABI::Windows::UI::WindowId;
using Microsoft::WRL::ComPtr;
using Microsoft::WRL::Wrappers::HStringReference;
namespace WRL = Microsoft::WRL;
namespace Foundation = ABI::Windows::Foundation;
namespace Collections = ABI::Windows::Foundation::Collections;
namespace Capture = ABI::Windows::Graphics::Capture;
namespace DirectX = ABI::Windows::Graphics::DirectX;

namespace {

// Windows.Graphics.Capture.IDisplayGraphicsCaptureSession, which the SDK's header does not have yet.
struct __declspec(uuid("bb91f61b-218a-587d-8580-2701a74c0525")) __declspec(novtable) DisplaySession : IInspectable {
    virtual HRESULT STDMETHODCALLTYPE SetWindowExclusionList(Collections::IIterable<WindowId>* windows, UINT64* picture) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetWindowExclusionList(Collections::IVectorView<WindowId>** windows) = 0;
};

class WindowIterator : public WRL::RuntimeClass<WRL::RuntimeClassFlags<WRL::WinRtClassicComMix>, Collections::IIterator<WindowId>> {
public:
    //@own: the list walked
    explicit WindowIterator(std::vector<WindowId> windows) : windows_(std::move(windows)) {}
    //@own: IIterator
    HRESULT STDMETHODCALLTYPE get_Current(WindowId* current) override {
        if (at_ >= windows_.size()) return E_BOUNDS;
        *current = windows_[at_];
        return S_OK;
    }
    //@own: IIterator
    HRESULT STDMETHODCALLTYPE get_HasCurrent(boolean* has) override { return *has = at_ < windows_.size(), S_OK; }
    //@own: IIterator
    HRESULT STDMETHODCALLTYPE MoveNext(boolean* has) override {
        if (at_ < windows_.size()) ++at_;
        return get_HasCurrent(has);
    }
    //@own: IIterator
    HRESULT STDMETHODCALLTYPE GetMany(unsigned capacity, WindowId* items, unsigned* count) override {
        for (*count = 0; *count < capacity && at_ < windows_.size(); ++*count)
            items[*count] = windows_[at_++];
        return S_OK;
    }

private:
    std::vector<WindowId> windows_;
    std::size_t at_ = 0;
};

class WindowList : public WRL::RuntimeClass<WRL::RuntimeClassFlags<WRL::WinRtClassicComMix>, Collections::IIterable<WindowId>> {
public:
    //@own: a window's id is its handle
    explicit WindowList(const std::vector<void*>& windows) {
        for (void* window : windows)
            windows_.push_back({static_cast<UINT64>(reinterpret_cast<std::uintptr_t>(window))});
    }
    //@own: IIterable
    HRESULT STDMETHODCALLTYPE First(Collections::IIterator<WindowId>** first) override { return *first = WRL::Make<WindowIterator>(windows_).Detach(), S_OK; }

private:
    std::vector<WindowId> windows_;
};

//@own: the failing call and its HRESULT
bool Fail(std::string* error, const char* call, HRESULT hr) {
    char text[160];
    std::snprintf(text, sizeof text, "%s failed: HRESULT 0x%08lX", call, static_cast<unsigned long>(hr));
    if (error != nullptr) *error = text;
    return false;
}

//@own: the runtime's calls from a thread that did not start it, without taking its apartment
void StartRuntime() {
    static const HRESULT started = [] {
        CO_MTA_USAGE_COOKIE cookie{};
        return CoIncrementMTAUsage(&cookie);
    }();
    static_cast<void>(started);
}

//@own: an object of the runtime ended
template <typename T>
void Close(const ComPtr<T>& object) {
    ComPtr<Foundation::IClosable> closable;
    if (object && SUCCEEDED(object.As(&closable))) closable->Close();
}

using Arrived = Foundation::ITypedEventHandler<Capture::Direct3D11CaptureFramePool*, IInspectable*>;

} // namespace

struct MonitorSession::Impl {
    ComPtr<Capture::IDirect3D11CaptureFramePool> pool;
    ComPtr<Capture::IGraphicsCaptureSession> session;
    ComPtr<DisplaySession> display;
    EventRegistrationToken token{};
    std::vector<Render::Bounds> changed;

    //@own: no picture is told of after it
    ~Impl() {
        if (pool && token.value != 0) pool->remove_FrameArrived(token);
        Close(session), Close(pool);
    }
};

//@own: defined where Impl is complete
MonitorSession::MonitorSession() : impl_(std::make_unique<Impl>()) {}
//@own: the session ends with it
MonitorSession::~MonitorSession() = default;

//@own: whether this Windows has the list, and pictures of what changed alone
bool MonitorSession::Supported() {
    static const bool supported = [] {
        StartRuntime();
        ComPtr<Foundation::Metadata::IApiInformationStatics> information;
        if (FAILED(RoGetActivationFactory(HStringReference(RuntimeClass_Windows_Foundation_Metadata_ApiInformation).Get(), IID_PPV_ARGS(&information)))) return false;
        boolean list = false, parts = false;
        information->IsMethodPresent(HStringReference(L"Windows.Graphics.Capture.IDisplayGraphicsCaptureSession").Get(), HStringReference(L"SetWindowExclusionList").Get(), &list);
        information->IsPropertyPresent(HStringReference(RuntimeClass_Windows_Graphics_Capture_GraphicsCaptureSession).Get(), HStringReference(L"DirtyRegionMode").Get(), &parts);
        return list && parts;
    }();
    return supported;
}

//@own: the monitor's session begun, without the pointer or the system's frame around what is captured
std::unique_ptr<MonitorSession> MonitorSession::Create(ID3D11Device5* device, void* monitor, const std::vector<void*>& without, std::function<void()> arrived, std::string* error) {
    StartRuntime();
    std::unique_ptr<MonitorSession> made(new MonitorSession());
    Impl& impl = *made->impl_;
    // The system makes its pictures on threads of its own.
    ComPtr<ID3D11Multithread> threads;
    if (SUCCEEDED(device->QueryInterface(IID_PPV_ARGS(&threads)))) threads->SetMultithreadProtected(TRUE);
    ComPtr<IDXGIDevice> dxgi;
    ComPtr<IInspectable> inspectable;
    ComPtr<DirectX::Direct3D11::IDirect3DDevice> direct;
    HRESULT hr = device->QueryInterface(IID_PPV_ARGS(&dxgi));
    if (SUCCEEDED(hr)) hr = CreateDirect3D11DeviceFromDXGIDevice(dxgi.Get(), &inspectable);
    if (SUCCEEDED(hr)) hr = inspectable.As(&direct);
    if (FAILED(hr)) return Fail(error, "CreateDirect3D11DeviceFromDXGIDevice", hr), nullptr;

    ComPtr<IGraphicsCaptureItemInterop> items;
    ComPtr<Capture::IGraphicsCaptureItem> item;
    ABI::Windows::Graphics::SizeInt32 size{};
    hr = RoGetActivationFactory(HStringReference(RuntimeClass_Windows_Graphics_Capture_GraphicsCaptureItem).Get(), IID_PPV_ARGS(&items));
    if (SUCCEEDED(hr)) hr = items->CreateForMonitor(static_cast<HMONITOR>(monitor), IID_PPV_ARGS(&item));
    if (SUCCEEDED(hr)) hr = item->get_Size(&size);
    if (FAILED(hr)) return Fail(error, "IGraphicsCaptureItemInterop::CreateForMonitor", hr), nullptr;

    ComPtr<Capture::IDirect3D11CaptureFramePoolStatics2> pools;
    hr = RoGetActivationFactory(HStringReference(RuntimeClass_Windows_Graphics_Capture_Direct3D11CaptureFramePool).Get(), IID_PPV_ARGS(&pools));
    if (SUCCEEDED(hr)) hr = pools->CreateFreeThreaded(direct.Get(), DirectX::DirectXPixelFormat_R16G16B16A16Float, 2, size, &impl.pool);
    if (SUCCEEDED(hr)) hr = impl.pool->CreateCaptureSession(item.Get(), &impl.session);
    if (FAILED(hr)) return Fail(error, "IDirect3D11CaptureFramePool::CreateCaptureSession", hr), nullptr;

    ComPtr<Capture::IGraphicsCaptureSession2> pointer;
    ComPtr<Capture::IGraphicsCaptureSession3> border;
    ComPtr<Capture::IGraphicsCaptureSession4> parts;
    ComPtr<Capture::IGraphicsCaptureSession5> pace;
    hr = impl.session.As(&pointer);
    if (SUCCEEDED(hr)) hr = pointer->put_IsCursorCaptureEnabled(false);
    if (SUCCEEDED(hr)) hr = impl.session.As(&border);
    if (SUCCEEDED(hr)) hr = border->put_IsBorderRequired(false);
    if (SUCCEEDED(hr)) hr = impl.session.As(&parts);
    if (SUCCEEDED(hr)) hr = parts->put_DirtyRegionMode(Capture::GraphicsCaptureDirtyRegionMode_ReportAndRender);
    // Every refresh of the monitor: the interval is a floor, in units of 100 ns, and sixty a second without one.
    if (SUCCEEDED(hr)) hr = impl.session.As(&pace);
    if (SUCCEEDED(hr)) hr = pace->put_MinUpdateInterval({10000});
    if (SUCCEEDED(hr)) hr = impl.session.As(&impl.display);
    if (FAILED(hr)) return Fail(error, "IGraphicsCaptureSession's options", hr), nullptr;
    if (!made->LeaveOut(without, error)) return nullptr;

    const auto handler = WRL::Callback<WRL::Implements<WRL::RuntimeClassFlags<WRL::ClassicCom>, Arrived, WRL::FtmBase>>(
        [tell = std::move(arrived)](Capture::IDirect3D11CaptureFramePool*, IInspectable*) { return tell(), S_OK; });
    hr = impl.pool->add_FrameArrived(handler.Get(), &impl.token);
    if (SUCCEEDED(hr)) hr = impl.session->StartCapture();
    if (FAILED(hr)) return Fail(error, "IGraphicsCaptureSession::StartCapture", hr), nullptr;
    return made;
}

//@own: the list replaced
bool MonitorSession::LeaveOut(const std::vector<void*>& windows, std::string* error) {
    const ComPtr<WindowList> list = WRL::Make<WindowList>(windows);
    UINT64 picture = 0;
    const HRESULT hr = impl_->display->SetWindowExclusionList(list.Get(), &picture);
    return SUCCEEDED(hr) || Fail(error, "IDisplayGraphicsCaptureSession::SetWindowExclusionList", hr);
}

//@own: the pictures that wait, each given back once it was taken
bool MonitorSession::Take(const std::function<bool(ID3D11Texture2D* picture, const std::vector<Render::Bounds>& changed)>& take, std::string* error) {
    for (;;) {
        ComPtr<Capture::IDirect3D11CaptureFrame> frame;
        HRESULT hr = impl_->pool->TryGetNextFrame(&frame);
        if (FAILED(hr)) return Fail(error, "IDirect3D11CaptureFramePool::TryGetNextFrame", hr);
        if (!frame) return true;
        ComPtr<Capture::IDirect3D11CaptureFrame2> parts;
        ComPtr<Collections::IVectorView<ABI::Windows::Graphics::RectInt32>> regions;
        ComPtr<DirectX::Direct3D11::IDirect3DSurface> surface;
        ComPtr<::Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess> access;
        ComPtr<ID3D11Texture2D> picture;
        unsigned count = 0;
        hr = frame.As(&parts);
        if (SUCCEEDED(hr)) hr = parts->get_DirtyRegions(&regions);
        if (SUCCEEDED(hr)) hr = regions->get_Size(&count);
        if (SUCCEEDED(hr)) hr = frame->get_Surface(&surface);
        if (SUCCEEDED(hr)) hr = surface.As(&access);
        if (SUCCEEDED(hr)) hr = access->GetInterface(IID_PPV_ARGS(&picture));
        impl_->changed.clear();
        for (unsigned i = 0; i < count && SUCCEEDED(hr); ++i) {
            ABI::Windows::Graphics::RectInt32 region{};
            hr = regions->GetAt(i, &region);
            impl_->changed.push_back({region.X, region.Y, region.Width, region.Height});
        }
        const bool taken = SUCCEEDED(hr) ? take(picture.Get(), impl_->changed) : Fail(error, "IDirect3D11CaptureFrame's picture", hr);
        Close(frame);
        if (!taken) return false;
    }
}

} // namespace Glassier::Platform
