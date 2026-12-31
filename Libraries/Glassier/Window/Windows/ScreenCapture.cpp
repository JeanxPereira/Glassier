#include <Glassier/Window/ScreenCapture.h>
#include <Glassier/Render/GpuDevice.h>
#include <Glassier/Render/GpuSurface.h>
#include "Window/MonitorColor.h"
#include "Window/MonitorSession.h"
#include "Window/WatchedChanges.h"

#include <windows.h>
#include <d3d11_4.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <atomic>
#include <cstdio>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#pragma clang diagnostic ignored "-Wlanguage-extension-token"

namespace Glassier::Platform {

using Microsoft::WRL::ComPtr;

namespace {

//@own: the failing call and its HRESULT
bool Fail(std::string* error, const char* call, HRESULT hr) {
    char text[160];
    std::snprintf(text, sizeof text, "%s failed: HRESULT 0x%08lX", call, static_cast<unsigned long>(hr));
    if (error != nullptr) *error = text;
    return false;
}

// An event of the system, closed with it.
class Event {
public:
    explicit Event(bool manual, bool set = false) : handle_(CreateEventW(nullptr, manual, set, nullptr)) {}
    ~Event() { CloseHandle(handle_); }
    Event(const Event&) = delete;
    Event& operator=(const Event&) = delete;
    void Set() const { SetEvent(handle_); }
    HANDLE Handle() const { return handle_; }
    bool Wait(DWORD milliseconds) const { return WaitForSingleObject(handle_, milliseconds) == WAIT_OBJECT_0; }

private:
    HANDLE handle_;
};

// What the system's thread touches when a session has a picture. It may still be in there when the capture goes, so it holds this itself.
struct Bell {
    Event arrived{false};
    std::atomic<bool> told{false};
    std::function<void()> tell;
};

constexpr UINT kTurn = 100;       // how long the thread waits for a picture before it looks for its end, in milliseconds
constexpr DWORD kRefused = 250;   // and between two tries of a duplication that the system refuses

} // namespace

// The duplication belongs to the thread that waits in the system for its next picture until `arrived`, and to the caller's from then until
// `taken`: the two never use it at once.
struct ScreenCapture::Impl {
    std::shared_ptr<GpuDevice> gpu;
    ComPtr<ID3D11Device5> device;   // not the one that draws: the thread waits on it
    ComPtr<IDXGIOutput5> output;
    MonitorColor color;
    bool rotated = false;
    ComPtr<IDXGIOutputDuplication> duplication;
    RECT monitor{};
    RECT region{};   // in the monitor's pixels
    std::unique_ptr<GpuSurface> surface;
    GpuSurface::Kind held = GpuSurface::Kind::Screen;
    bool whole = true;   // the next picture is taken whatever changed; the caller's
    bool renewed = true; // the duplication is another than the last picture's; handed over with it
    WatchedChanges changes;        // in the region's pixels
    Render::Bounds answered{};     // what the last Changed was of
    std::vector<std::uint8_t> metadata;
    Event arrived{false}, taken{false, true}, ending{true};
    HRESULT result = S_OK;         // the picture handed over
    DXGI_OUTDUPL_FRAME_INFO info{};
    ComPtr<IDXGIResource> resource;
    std::function<void()> tell;
    std::thread thread;
    // In the place of all that, where the system can leave windows out of the picture.
    HMONITOR on = nullptr;
    std::vector<void*> without;
    std::shared_ptr<Bell> bell;
    std::unique_ptr<MonitorSession> session;

    //@own: the thread first, the duplication after
    ~Impl() {
        ending.Set();
        if (thread.joinable()) thread.join();
    }

    //@own: the thread: a picture waited for in the system, handed over, and the next only once that one was taken
    void Follow() {
        SetThreadDescription(GetCurrentThread(), L"Glassier screen capture");
        const HANDLE either[] = {ending.Handle(), taken.Handle()};
        while (WaitForMultipleObjects(2, either, FALSE, INFINITE) == WAIT_OBJECT_0 + 1) {
            while (!ending.Wait(0)) {
                if (!duplication && !Duplicate(nullptr)) {
                    if (ending.Wait(kRefused)) return;
                    continue;
                }
                resource.Reset();
                result = duplication->AcquireNextFrame(kTurn, &info, &resource);
                if (result == DXGI_ERROR_WAIT_TIMEOUT) continue;
                if (result == DXGI_ERROR_ACCESS_LOST) {
                    duplication.Reset();
                    continue;
                }
                // The pointer alone, or a first picture that has no image yet: the next has it.
                if (SUCCEEDED(result) && info.LastPresentTime.QuadPart == 0) {
                    resource.Reset(), duplication->ReleaseFrame();
                    continue;
                }
                arrived.Set();
                if (tell) tell();
                break;
            }
        }
    }

    //@own: the rectangle's surface in the picture's own format
    bool Hold(ID3D11Texture2D* picture, std::string* error) {
        D3D11_TEXTURE2D_DESC description{};
        picture->GetDesc(&description);
        if (description.Format != DXGI_FORMAT_R16G16B16A16_FLOAT && description.Format != DXGI_FORMAT_B8G8R8A8_UNORM) {
            if (error != nullptr) *error = "ScreenCapture: the desktop's picture is in format " + std::to_string(description.Format);
            return false;
        }
        const GpuSurface::Kind kind = description.Format == DXGI_FORMAT_B8G8R8A8_UNORM ? GpuSurface::Kind::Screen : GpuSurface::Kind::Piece;
        const int width = region.right - region.left, height = region.bottom - region.top;
        if (surface && surface->Width() == width && surface->Height() == height && held == kind) return true;
        surface = GpuSurface::Create(gpu, device.Get(), width, height, error, kind), held = kind;
        return surface != nullptr;
    }

    //@own: the duplication made; false while the system refuses one
    bool Duplicate(std::string* error) {
        duplication.Reset();
        // Asked for halves first: a compositor that works in them hands bytes out linear, the dark tones lost.
        const DXGI_FORMAT formats[] = {DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_B8G8R8A8_UNORM};
        const HRESULT hr = output->DuplicateOutput1(device.Get(), 0, 2, formats, &duplication);
        if (FAILED(hr)) return Fail(error, "IDXGIOutput5::DuplicateOutput1", hr);
        color = ColorOf(on);
        DXGI_OUTDUPL_DESC description{};
        duplication->GetDesc(&description);
        if (description.Rotation != DXGI_MODE_ROTATION_IDENTITY && description.Rotation != DXGI_MODE_ROTATION_UNSPECIFIED) {
            duplication.Reset(), rotated = true;
            if (error != nullptr) *error = "ScreenCapture: a rotated monitor is not handled";
            return false;
        }
        renewed = true;
        return true;
    }

    //@own: the region from its own corner
    RECT All() const { return {0, 0, region.right - region.left, region.bottom - region.top}; }

    //@own: whether what changed since the last answer is watched, and then it is answered
    Result Answer() {
        const std::optional<Render::Bounds> box = changes.Take();
        if (box) answered = *box;
        return box ? Result::Changed : Result::Unchanged;
    }

    //@own: what of one of the monitor's rectangles is in the region, from its corner, noted; into the box as well
    void Note(const RECT& changed, RECT& box) {
        RECT met{};
        if (!IntersectRect(&met, &changed, &region)) return;
        OffsetRect(&met, -region.left, -region.top);
        UnionRect(&box, &box, &met);
        changes.Add({met.left, met.top, met.right - met.left, met.bottom - met.top});
    }

    //@own: a part of the monitor's picture into the surface
    bool Copy(ID3D11Texture2D* picture, const RECT& part, std::string* error) {
        return Hold(picture, error) && surface->CopyFrom(picture, region.left, region.top, {part.left, part.top, part.right - part.left, part.bottom - part.top}, error);
    }

    //@own: the session's pictures copied where they changed, the first of them whole
    bool TakeAll(std::string* error) {
        bell->told = false;
        return session->Take(
            [&](ID3D11Texture2D* picture, const std::vector<Render::Bounds>& changed) {
                RECT box{};
                if (std::exchange(whole, false)) Note(region, box);
                else
                    for (const Render::Bounds& c : changed)
                        Note({c.x, c.y, c.x + c.w, c.y + c.h}, box);
                return IsRectEmpty(&box) || Copy(picture, box, error);
            },
            error);
    }

    //@own: the picture's changes in the region, from its corner, noted one by one, and their box; all of the region when the system does not say
    RECT Touched() {
        const auto everything = [&] {
            changes.Add({0, 0, All().right, All().bottom});
            return All();
        };
        if (whole || info.TotalMetadataBufferSize == 0) return everything();
        metadata.resize(info.TotalMetadataBufferSize);
        RECT box{};
        UINT used = 0;
        auto* moves = reinterpret_cast<DXGI_OUTDUPL_MOVE_RECT*>(metadata.data());
        if (FAILED(duplication->GetFrameMoveRects(static_cast<UINT>(metadata.size()), moves, &used))) return everything();
        for (UINT i = 0; i < used / sizeof(DXGI_OUTDUPL_MOVE_RECT); ++i)
            Note(moves[i].DestinationRect, box);
        auto* dirty = reinterpret_cast<RECT*>(metadata.data());
        if (FAILED(duplication->GetFrameDirtyRects(static_cast<UINT>(metadata.size()), dirty, &used))) return everything();
        for (UINT i = 0; i < used / sizeof(RECT); ++i)
            Note(dirty[i], box);
        return box;
    }
};

//@own: defined where Impl is complete
ScreenCapture::ScreenCapture() : impl_(std::make_unique<Impl>()) {}

//@own: the duplication ends with it
ScreenCapture::~ScreenCapture() = default;

//@own: as the session has it
bool ScreenCapture::LeavesOut() { return MonitorSession::Supported(); }

//@own: the monitor a point is on: its session, begun with the region, or its output duplicated
std::unique_ptr<ScreenCapture> ScreenCapture::Create(std::shared_ptr<GpuDevice> gpu, int x, int y, std::vector<void*> without, std::function<void()> arrived, std::string* error) {
    std::unique_ptr<ScreenCapture> capture(new ScreenCapture());
    Impl& impl = *capture->impl_;
    impl.gpu = std::move(gpu);
    impl.device = impl.gpu->WaitingD3D11(error);
    if (!impl.device) return nullptr;
    const HMONITOR wanted = impl.on = MonitorFromPoint({x, y}, MONITOR_DEFAULTTONEAREST);
    if (LeavesOut()) {
        MONITORINFO info{};
        info.cbSize = sizeof info;
        if (!GetMonitorInfoW(wanted, &info)) return Fail(error, "GetMonitorInfoW", HRESULT_FROM_WIN32(GetLastError())), nullptr;
        impl.monitor = info.rcMonitor, impl.color = ColorOf(wanted);
        impl.without = std::move(without);
        impl.bell = std::make_shared<Bell>(), impl.bell->tell = std::move(arrived);
        return capture;
    }
    ComPtr<IDXGIOutput> output;
    for (UINT i = 0; impl.gpu->Adapter()->EnumOutputs(i, &output) == S_OK; ++i, output.Reset()) {
        DXGI_OUTPUT_DESC description{};
        if (FAILED(output->GetDesc(&description)) || description.Monitor != wanted) continue;
        impl.monitor = description.DesktopCoordinates;
        const HRESULT hr = output.As(&impl.output);
        if (FAILED(hr)) return Fail(error, "IDXGIOutput::QueryInterface(IDXGIOutput5)", hr), nullptr;
        break;
    }
    if (!impl.output) {
        if (error != nullptr) *error = "ScreenCapture: the monitor is not one of the GPU device's adapter";
        return nullptr;
    }
    // One the system refuses for now (the secure desktop) is asked for again by the thread.
    std::string refused;
    if (!impl.Duplicate(&refused) && impl.rotated) {
        if (error != nullptr) *error = refused;
        return nullptr;
    }
    impl.tell = std::move(arrived);
    impl.thread = std::thread([&impl] { impl.Follow(); });
    return capture;
}

//@own: the rectangle and its surface
bool ScreenCapture::SetRegion(int x, int y, int width, int height, std::string* error) {
    Impl& impl = *impl_;
    const RECT region{x - impl.monitor.left, y - impl.monitor.top, x - impl.monitor.left + width, y - impl.monitor.top + height};
    if (width <= 0 || height <= 0 || region.left < 0 || region.top < 0 || region.right > impl.monitor.right - impl.monitor.left ||
        region.bottom > impl.monitor.bottom - impl.monitor.top) {
        if (error != nullptr) *error = "ScreenCapture::SetRegion: the rectangle leaves the monitor";
        return false;
    }
    impl.region = region, impl.whole = true;
    if (!LeavesOut()) return true;
    // Only a session's first picture is whole.
    impl.session.reset(), impl.bell->told = false;
    impl.session = MonitorSession::Create(impl.device.Get(), impl.on, impl.without, [bell = impl.bell] {
        bell->arrived.Set();
        if (!bell->told.exchange(true) && bell->tell) bell->tell();
    }, error);
    return impl.session != nullptr;
}

//@own: other windows left out
bool ScreenCapture::LeaveOut(std::vector<void*> windows, std::string* error) {
    impl_->without = std::move(windows);
    return !impl_->session || impl_->session->LeaveOut(impl_->without, error);
}

//@own: the part whose changes are answered
void ScreenCapture::Watch(std::optional<Render::Bounds> part) {
    impl_->changes.Watch(part);
}

//@own: what changed of the newest picture's rectangle copied, and answered when it is watched
ScreenCapture::Result ScreenCapture::Acquire(unsigned milliseconds, std::string* error) {
    Impl& impl = *impl_;
    if (IsRectEmpty(&impl.region)) return Result::Failed;
    if (!(impl.session ? impl.bell->arrived : impl.arrived).Wait(milliseconds)) return impl.Answer();
    if (impl.session) return impl.TakeAll(error) ? impl.Answer() : Result::Failed;
    if (FAILED(impl.result)) return Fail(error, "IDXGIOutputDuplication::AcquireNextFrame", impl.result), Result::Failed;
    impl.whole = std::exchange(impl.renewed, false) || impl.whole;
    const RECT part = impl.Touched();
    bool copied = true;
    if (!IsRectEmpty(&part)) {
        ComPtr<ID3D11Texture2D> texture;
        const HRESULT as = impl.resource.As(&texture);
        copied = SUCCEEDED(as) ? impl.Copy(texture.Get(), part, error) : Fail(error, "IDXGIResource::QueryInterface(ID3D11Texture2D)", as);
        impl.whole = impl.whole && !copied;
    }
    impl.resource.Reset(), impl.duplication->ReleaseFrame();
    impl.taken.Set();
    return copied ? impl.Answer() : Result::Failed;
}

//@own: the last answer's box
Render::Bounds ScreenCapture::Changes() const { return impl_->answered; }
//@own: all that changed and was not answered
std::optional<Render::Bounds> ScreenCapture::Owed() { return impl_->changes.TakeAll(); }
//@own: accessor
GpuSurface& ScreenCapture::Surface() { return *impl_->surface; }
//@own: accessor
double ScreenCapture::White() const { return impl_->color.white; }
//@own: accessor
bool ScreenCapture::Linear() const { return impl_->color.linear; }
//@own: the monitor's colour as it is now; a duplication learns its own when it is made again
void ScreenCapture::RefreshColor() {
    if (LeavesOut()) impl_->color = ColorOf(impl_->on);
}

} // namespace Glassier::Platform
