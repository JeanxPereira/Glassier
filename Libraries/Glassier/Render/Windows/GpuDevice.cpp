#include "Render/GpuDeviceImpl.h"

#include <windows.h>
#include <d3d11_4.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <cstdio>
#include <cstring>

// IID_PPV_ARGS expands to __uuidof, a Microsoft extension token that -Wpedantic flags.
#pragma clang diagnostic ignored "-Wlanguage-extension-token"

namespace Glassier::Platform {

namespace {

using Microsoft::WRL::ComPtr;

//@own: error text naming the failing call and its HRESULT
bool FailHr(std::string& error, const char* call, HRESULT hr) {
    char text[160];
    std::snprintf(text, sizeof(text), "%s failed: HRESULT 0x%08lX", call, static_cast<unsigned long>(hr));
    error = text;
    return false;
}

#define GLASSIER_HR(expr, call)                           \
    do {                                                  \
        const HRESULT hr_ = (expr);                       \
        if (FAILED(hr_)) return FailHr(error, call, hr_); \
    } while (0)

} // namespace

struct GpuDevice::Impl::Native {
    ComPtr<IDXGIFactory2> factory;
    ComPtr<IDXGIAdapter1> adapter;
    ComPtr<ID3D11Device5> d3d;
    ComPtr<ID3D11DeviceContext4> context;
    ComPtr<ID3D11Device5> waiting;
};

//@own: the DXGI adapter with an output on the window's monitor (DCompAlpha spike)
bool GpuDevice::Impl::FindNative(void* handle, std::string& error) {
    native = std::make_shared<Native>();
    const HWND window = static_cast<HWND>(handle);
    ComPtr<IDXGIAdapter1>& adapter = native->adapter;
    GLASSIER_HR(CreateDXGIFactory2(0, IID_PPV_ARGS(&native->factory)), "CreateDXGIFactory2");
    const HMONITOR monitor = window != nullptr ? MonitorFromWindow(window, MONITOR_DEFAULTTOPRIMARY)
                                               : MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY);
    for (UINT i = 0; !adapter; ++i) {
        ComPtr<IDXGIAdapter1> candidate;
        if (native->factory->EnumAdapters1(i, &candidate) == DXGI_ERROR_NOT_FOUND) break;
        for (UINT j = 0;; ++j) {
            ComPtr<IDXGIOutput> output;
            if (candidate->EnumOutputs(j, &output) == DXGI_ERROR_NOT_FOUND) break;
            DXGI_OUTPUT_DESC description;
            output->GetDesc(&description);
            if (description.Monitor == monitor) adapter = candidate;
        }
    }
    return adapter ? true : (error = "no DXGI adapter drives the window's monitor", false);
}

//@own: D3D11 device on the adapter FindNative found (DCompAlpha spike)
bool GpuDevice::Impl::CreateNative(std::string& error) {
    const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1};
    ComPtr<ID3D11Device> device11;
    ComPtr<ID3D11DeviceContext> context11;
    // With video support when the driver has it, so a program can decode a film on this device and hand its pictures to a GpuSurface
    // with no copy through memory; a driver without it gives the device as before.
    HRESULT made = D3D11CreateDevice(native->adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT | D3D11_CREATE_DEVICE_VIDEO_SUPPORT,
                                     levels, 1, D3D11_SDK_VERSION, &device11, nullptr, &context11);
    if (FAILED(made))
        made = D3D11CreateDevice(native->adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels, 1, D3D11_SDK_VERSION, &device11,
                                 nullptr, &context11);
    GLASSIER_HR(made, "D3D11CreateDevice");
    GLASSIER_HR(device11.As(&native->d3d), "ID3D11Device::QueryInterface(ID3D11Device5)");
    GLASSIER_HR(context11.As(&native->context), "ID3D11DeviceContext::QueryInterface(ID3D11DeviceContext4)");
    // The immediate context is called from more than one thread once a decoder works on the device beside the window's thread.
    ComPtr<ID3D11Multithread> threads;
    if (SUCCEEDED(context11.As(&threads))) threads->SetMultithreadProtected(TRUE);
    return true;
}

//@own: nothing beyond Vulkan's own: the windows are DirectComposition's
std::span<const char* const> GpuDevice::Impl::InstanceExtensions() { return {}; }

//@own: D3D11's textures and fences imported
std::span<const char* const> GpuDevice::Impl::DeviceExtensions() {
    static constexpr const char* names[] = {VK_KHR_EXTERNAL_MEMORY_WIN32_EXTENSION_NAME, VK_KHR_EXTERNAL_SEMAPHORE_WIN32_EXTENSION_NAME};
    return names;
}

//@own: nothing more
std::span<const char* const> GpuDevice::Impl::WantedExtensions() { return {}; }

//@own: the physical device whose LUID is the D3D11 adapter's
VkPhysicalDevice GpuDevice::Impl::ChoosePhysical(const std::vector<VkPhysicalDevice>& devices, std::string& error) const {
    DXGI_ADAPTER_DESC1 description;
    native->adapter->GetDesc1(&description);
    VkPhysicalDevice chosen = VK_NULL_HANDLE;
    for (const VkPhysicalDevice candidate : devices) {
        VkPhysicalDeviceIDProperties id{};
        id.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES;
        VkPhysicalDeviceProperties2 properties{};
        properties.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
        properties.pNext = &id;
        vkGetPhysicalDeviceProperties2(candidate, &properties);
        if (id.deviceLUIDValid && std::memcmp(id.deviceLUID, &description.AdapterLuid, VK_LUID_SIZE) == 0) chosen = candidate;
    }
    if (chosen == VK_NULL_HANDLE) error = "no Vulkan physical device has the D3D11 adapter's LUID";
    return chosen;
}

//@own: whether D3D11's device was removed
bool GpuDevice::Impl::Lost() const { return native->d3d->GetDeviceRemovedReason() != S_OK; }

//@own: accessor
IDXGIFactory2* GpuDevice::Factory() const { return impl_->native->factory.Get(); }
//@own: accessor
IDXGIAdapter1* GpuDevice::Adapter() const { return impl_->native->adapter.Get(); }
//@own: accessor
ID3D11Device5* GpuDevice::D3D11() const { return impl_->native->d3d.Get(); }
//@own: accessor
ID3D11DeviceContext4* GpuDevice::D3D11Context() const { return impl_->native->context.Get(); }

//@own: the second device, made once
ID3D11Device5* GpuDevice::WaitingD3D11(std::string* message) const {
    Impl::Native& native = *impl_->native;
    if (native.waiting) return native.waiting.Get();
    const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1};
    ComPtr<ID3D11Device> device;
    HRESULT made = D3D11CreateDevice(native.adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels, 1, D3D11_SDK_VERSION, &device, nullptr, nullptr);
    if (SUCCEEDED(made)) made = device.As(&native.waiting);
    if (std::string error; FAILED(made) && !FailHr(error, "D3D11CreateDevice", made) && message != nullptr) *message = error;
    return native.waiting.Get();
}

} // namespace Glassier::Platform
